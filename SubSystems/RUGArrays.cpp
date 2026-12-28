#include "RUGArrays.h"

// It is also a multiple of the size of one vertex, one point and one triangle.
const size_t RUG_PIECE_SIZE = 1024 * 1024 / 48 * 48;
const size_t RUG_READING_THREAD_COUNT = 8;
// With bigger steps Windows does not read ahead and a hard disk becomes slower.
const size_t RUG_READING_STEP_SIZE = 128 * 1024;
// 250 MB per second, hard disks are slower and solid state drives are faster.
const uint64_t RUG_SLOW_DISK_NANOSECONDS_PER_BYTE = 4;

RUGArrayReader::RUGArrayReader(const std::string& FilePath) : FilePath(FilePath) {}

void RUGArrayReader::AddPieces(std::fstream& File, size_t ByteCount)
{
	const size_t FileOffset = static_cast<size_t>(File.tellg());
	for (size_t ByteOffset = 0; ByteOffset < ByteCount; ByteOffset += RUG_PIECE_SIZE)
		Pieces.push_back({ Arrays.size() - 1, FileOffset + ByteOffset, ByteOffset, std::min(RUG_PIECE_SIZE, ByteCount - ByteOffset) });

	File.seekg(FileOffset + ByteCount, std::ios::beg);
}

void RUGArrayReader::AddArray(std::fstream& File, size_t ByteCount, std::function<void()> Allocate, std::function<void(size_t ByteOffset, const char* Data, size_t ByteCount)> Store)
{
	Arrays.push_back({ Allocate, Store, nullptr });
	AddPieces(File, ByteCount);
}

static bool ReadFromFile(FILE* File, size_t FileOffset, char* Destination, size_t ByteCount, size_t MaxStepSize)
{
	bool bSuccess = _fseeki64(File, FileOffset, SEEK_SET) == 0;
	for (size_t i = 0; i < ByteCount && bSuccess; i += MaxStepSize)
	{
		const size_t StepSize = std::min(MaxStepSize, ByteCount - i);
		bSuccess = fread(Destination + i, 1, StepSize, File) == StepSize;
	}

	return bSuccess;
}

bool RUGArrayReader::ReadPieces(FILE* SharedFile, std::atomic<size_t>& NextPieceIndex)
{
	FILE* File = _fsopen(FilePath.c_str(), "rb", _SH_DENYNO);
	if (File == nullptr)
		return false;

	bool bSuccess = true;
	std::vector<char> Buffer;
	while (bSuccess)
	{
		// Hard disk is fast only when one file handle reads everything in order, so threads read from it in turns.
		std::unique_lock<std::mutex> ReadingTurn(ReadingMutex);
		const size_t PieceIndex = NextPieceIndex++;
		if (PieceIndex >= Pieces.size())
			break;

		const bool bReadInParallel = PieceIndex > 0 && TotalReadingTime <= TotalReadBytes * RUG_SLOW_DISK_NANOSECONDS_PER_BYTE;
		if (bReadInParallel)
			ReadingTurn.unlock();

		const Piece& CurrentPiece = Pieces[PieceIndex];
		const ArrayInFile& CurrentArray = Arrays[CurrentPiece.ArrayIndex];

		char* Destination = nullptr;
		if (CurrentArray.Store != nullptr)
		{
			Buffer.resize(RUG_PIECE_SIZE);
			Destination = Buffer.data();
		}
		else
		{
			Destination = CurrentArray.GetDestination() + CurrentPiece.ByteOffset;
		}

		const uint64_t StartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);
		bSuccess = ReadFromFile(bReadInParallel ? File : SharedFile, CurrentPiece.FileOffset, Destination, CurrentPiece.ByteCount, bReadInParallel ? RUG_PIECE_SIZE : RUG_READING_STEP_SIZE);
		TotalReadingTime += (TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS) - StartTime) / (bReadInParallel ? RUG_READING_THREAD_COUNT : 1);
		TotalReadBytes += CurrentPiece.ByteCount;
		if (!bReadInParallel)
			ReadingTurn.unlock();

		if (bSuccess && CurrentArray.Store != nullptr)
			CurrentArray.Store(CurrentPiece.ByteOffset, Destination, CurrentPiece.ByteCount);
	}

	fclose(File);
	return bSuccess;
}

bool RUGArrayReader::ReadAll()
{
	std::vector<FEUUID> ThreadIDs;
	auto StartThread = [&](std::function<void()> Func) {
		ThreadIDs.push_back(THREAD_POOL.CreateLightThread());
		THREAD_POOL.ExecuteLightThread(ThreadIDs.back(), Func);
	};

	auto WaitForThreads = [&]() {
		for (const FEUUID& ThreadID : ThreadIDs)
		{
			THREAD_POOL.WaitForLightThread(ThreadID);
			THREAD_POOL.RemoveLightThread(ThreadID);
		}
		ThreadIDs.clear();
	};

	for (const ArrayInFile& CurrentArray : Arrays)
		StartThread(CurrentArray.Allocate);
	WaitForThreads();

	FILE* SharedFile = _fsopen(FilePath.c_str(), "rb", _SH_DENYNO);
	if (SharedFile == nullptr)
		return false;

	std::atomic<bool> bSuccess = true;
	std::atomic<size_t> NextPieceIndex = 0;
	for (size_t i = 0; i < std::min(RUG_READING_THREAD_COUNT, Pieces.size()); i++)
	{
		StartThread([&]() {
			if (!ReadPieces(SharedFile, NextPieceIndex))
				bSuccess = false;
		});
	}
	WaitForThreads();
	fclose(SharedFile);

	return bSuccess;
}
