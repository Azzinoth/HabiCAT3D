#include "RUGArrays.h"
#include "zstd.h"

const size_t RUG_READING_THREAD_COUNT = 8;
// With bigger steps Windows does not read ahead and a hard disk becomes slower.
const size_t RUG_READING_STEP_SIZE = 128 * 1024;
// 250 MB per second, hard disks are slower and solid state drives are faster.
const uint64_t RUG_SLOW_DISK_NANOSECONDS_PER_BYTE = 4;

static void RunInLightThreads(size_t ThreadCount, const std::function<void()>& Func)
{
	std::vector<FEUUID> ThreadIDs;
	for (size_t i = 0; i < ThreadCount; i++)
	{
		ThreadIDs.push_back(THREAD_POOL.CreateLightThread());
		THREAD_POOL.ExecuteLightThread(ThreadIDs.back(), [&Func]() { Func(); });
	}

	for (const FEUUID& ThreadID : ThreadIDs)
	{
		THREAD_POOL.WaitForLightThread(ThreadID);
		THREAD_POOL.RemoveLightThread(ThreadID);
	}
}

template <typename ValueType>
static void ApplyFilterToValues(const char* Source, size_t ByteCount, size_t ValuesPerElement, char* Destination)
{
	const size_t ValueCount = ByteCount / sizeof(ValueType);
	const size_t BitCount = sizeof(ValueType) * 8;
	ValueType PreviousValues[4] = {};
	for (size_t i = 0; i < ValueCount; i++)
	{
		ValueType Value;
		std::memcpy(&Value, Source + i * sizeof(ValueType), sizeof(ValueType));
		ValueType& PreviousValue = PreviousValues[i % ValuesPerElement];
		const ValueType Difference = static_cast<ValueType>(Value - PreviousValue);
		PreviousValue = Value;

		// Small negative differences become small positive numbers.
		const ValueType Code = static_cast<ValueType>((Difference << 1) ^ (Difference >> (BitCount - 1) ? ~ValueType(0) : ValueType(0)));
		for (size_t j = 0; j < sizeof(ValueType); j++)
			Destination[j * ValueCount + i] = static_cast<char>(Code >> (j * 8));
	}
}

template <typename ValueType>
static void RemoveFilterFromValues(const char* Source, size_t ByteCount, size_t ValuesPerElement, char* Destination)
{
	const size_t ValueCount = ByteCount / sizeof(ValueType);
	const unsigned char* Planes = reinterpret_cast<const unsigned char*>(Source);
	ValueType PreviousValues[4] = {};
	for (size_t i = 0; i < ValueCount; i += ValuesPerElement)
	{
		for (size_t j = 0; j < ValuesPerElement && i + j < ValueCount; j++)
		{
			ValueType Code = 0;
			for (size_t k = 0; k < sizeof(ValueType); k++)
				Code |= static_cast<ValueType>(Planes[k * ValueCount + i + j]) << (k * 8);

			PreviousValues[j] += static_cast<ValueType>((Code >> 1) ^ (ValueType(0) - (Code & 1)));
			std::memcpy(Destination + (i + j) * sizeof(ValueType), &PreviousValues[j], sizeof(ValueType));
		}
	}
}

static void ApplyFilter(const char* Source, size_t ByteCount, size_t ValueSize, size_t ValuesPerElement, char* Destination)
{
	if (ValueSize == 8)
	{
		ApplyFilterToValues<uint64_t>(Source, ByteCount, ValuesPerElement, Destination);
	}
	else if (ValueSize == 4)
	{
		ApplyFilterToValues<uint32_t>(Source, ByteCount, ValuesPerElement, Destination);
	}
	else
	{
		ApplyFilterToValues<uint8_t>(Source, ByteCount, ValuesPerElement, Destination);
	}
}

static void RemoveFilter(const char* Source, size_t ByteCount, size_t ValueSize, size_t ValuesPerElement, char* Destination)
{
	if (ValueSize == 8)
	{
		RemoveFilterFromValues<uint64_t>(Source, ByteCount, ValuesPerElement, Destination);
	}
	else if (ValueSize == 4)
	{
		RemoveFilterFromValues<uint32_t>(Source, ByteCount, ValuesPerElement, Destination);
	}
	else
	{
		RemoveFilterFromValues<uint8_t>(Source, ByteCount, ValuesPerElement, Destination);
	}
}

// Piece that does not become smaller is stored without changes.
static std::vector<char> CompressPiece(ZSTD_CCtx* Context, const char* Source, size_t ByteCount, size_t ValueSize, size_t ValuesPerElement, RUG_ARRAY_FILTER Filter)
{
	std::vector<char> FilteredData;
	const char* DataToCompress = Source;
	if (Filter == RUG_ARRAY_FILTER::DELTA_BYTE_PLANES)
	{
		FilteredData.resize(ByteCount);
		ApplyFilter(Source, ByteCount, ValueSize, ValuesPerElement, FilteredData.data());
		DataToCompress = FilteredData.data();
	}

	std::vector<char> Result(ZSTD_compressBound(ByteCount));
	ZSTD_CCtx_setParameter(Context, ZSTD_c_compressionLevel, 1);
	ZSTD_CCtx_setParameter(Context, ZSTD_c_checksumFlag, 1);
	const size_t CompressedSize = ZSTD_compress2(Context, Result.data(), Result.size(), DataToCompress, ByteCount);
	if (ZSTD_isError(CompressedSize) || CompressedSize >= ByteCount)
		return std::vector<char>(Source, Source + ByteCount);

	return std::vector<char>(Result.begin(), Result.begin() + CompressedSize);
}

void WriteCompressedRUGArray(std::fstream& File, const void* Data, size_t ByteCount, size_t ValueSize, size_t ValuesPerElement)
{
	const char* Source = static_cast<const char*>(Data);
	const size_t PieceCount = (ByteCount + RUG_PIECE_SIZE - 1) / RUG_PIECE_SIZE;
	auto GetPieceSize = [&](size_t PieceIndex) { return std::min(RUG_PIECE_SIZE, ByteCount - PieceIndex * RUG_PIECE_SIZE); };

	// Several pieces show which way is better for the whole array.
	const size_t PiecesToTry = std::min<size_t>(5, PieceCount);
	std::atomic<size_t> SizeOfFilter[2] = { 0, 0 };
	std::atomic<size_t> NextTryIndex = 0;
	RunInLightThreads(PiecesToTry * 2, [&]() {
		const size_t TryIndex = NextTryIndex++;
		const size_t PieceIndex = PieceCount * (TryIndex / 2) / PiecesToTry;
		ZSTD_CCtx* Context = ZSTD_createCCtx();
		SizeOfFilter[TryIndex % 2] += CompressPiece(Context, Source + PieceIndex * RUG_PIECE_SIZE, GetPieceSize(PieceIndex), ValueSize, ValuesPerElement, static_cast<RUG_ARRAY_FILTER>(TryIndex % 2)).size();
		ZSTD_freeCCtx(Context);
	});
	const RUG_ARRAY_FILTER Filter = SizeOfFilter[1] < SizeOfFilter[0] ? RUG_ARRAY_FILTER::DELTA_BYTE_PLANES : RUG_ARRAY_FILTER::NONE;

	std::vector<std::vector<char>> CompressedPieces(PieceCount);
	std::atomic<size_t> NextPieceIndex = 0;
	RunInLightThreads(std::min<size_t>(THREAD_POOL.GetThreadCount(), PieceCount), [&]() {
		ZSTD_CCtx* Context = ZSTD_createCCtx();
		for (size_t i = NextPieceIndex++; i < PieceCount; i = NextPieceIndex++)
			CompressedPieces[i] = CompressPiece(Context, Source + i * RUG_PIECE_SIZE, GetPieceSize(i), ValueSize, ValuesPerElement, Filter);
		ZSTD_freeCCtx(Context);
	});

	std::vector<uint32_t> StoredSizes;
	for (const std::vector<char>& CurrentPiece : CompressedPieces)
		StoredSizes.push_back(static_cast<uint32_t>(CurrentPiece.size()));

	File.write(reinterpret_cast<const char*>(&Filter), sizeof(RUG_ARRAY_FILTER));
	File.write(reinterpret_cast<const char*>(StoredSizes.data()), sizeof(uint32_t) * StoredSizes.size());
	for (const std::vector<char>& CurrentPiece : CompressedPieces)
		File.write(CurrentPiece.data(), CurrentPiece.size());
}

RUGArrayReader::RUGArrayReader(const std::string& FilePath, bool bCompressed) : FilePath(FilePath), bCompressed(bCompressed) {}

void RUGArrayReader::AddPieces(std::fstream& File, size_t ByteCount)
{
	std::vector<uint32_t> StoredSizes;
	if (bCompressed)
	{
		File.read(reinterpret_cast<char*>(&Arrays.back().Filter), sizeof(RUG_ARRAY_FILTER));
		StoredSizes.resize((ByteCount + RUG_PIECE_SIZE - 1) / RUG_PIECE_SIZE);
		File.read(reinterpret_cast<char*>(StoredSizes.data()), sizeof(uint32_t) * StoredSizes.size());
	}

	size_t FileOffset = static_cast<size_t>(File.tellg());
	for (size_t ByteOffset = 0; ByteOffset < ByteCount; ByteOffset += RUG_PIECE_SIZE)
	{
		const size_t PieceSize = std::min(RUG_PIECE_SIZE, ByteCount - ByteOffset);
		const size_t StoredSize = bCompressed ? StoredSizes[ByteOffset / RUG_PIECE_SIZE] : PieceSize;
		Pieces.push_back({ Arrays.size() - 1, FileOffset, ByteOffset, PieceSize, StoredSize });
		FileOffset += StoredSize;
	}

	File.seekg(FileOffset, std::ios::beg);
}

void RUGArrayReader::AddArray(std::fstream& File, size_t ByteCount, size_t ValueSize, size_t ValuesPerElement, std::function<void()> Allocate, std::function<void(size_t ByteOffset, const char* Data, size_t ByteCount)> Store)
{
	Arrays.push_back({ Allocate, Store, nullptr, RUG_ARRAY_FILTER::NONE, ValueSize, ValuesPerElement });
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
	ZSTD_DCtx* Context = ZSTD_createDCtx();
	std::vector<char> Buffer;
	std::vector<char> CompressedData;
	std::vector<char> FilteredData;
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

		const bool bPieceIsCompressed = CurrentPiece.StoredByteCount < CurrentPiece.ByteCount;
		if (bPieceIsCompressed)
			CompressedData.resize(CurrentPiece.StoredByteCount);

		char* StoredData = bPieceIsCompressed ? CompressedData.data() : Destination;
		const uint64_t StartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);
		bSuccess = CurrentPiece.StoredByteCount <= CurrentPiece.ByteCount && ReadFromFile(bReadInParallel ? File : SharedFile, CurrentPiece.FileOffset, StoredData, CurrentPiece.StoredByteCount, bReadInParallel ? RUG_PIECE_SIZE : RUG_READING_STEP_SIZE);
		TotalReadingTime += (TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS) - StartTime) / (bReadInParallel ? RUG_READING_THREAD_COUNT : 1);
		TotalReadBytes += CurrentPiece.StoredByteCount;
		if (!bReadInParallel)
			ReadingTurn.unlock();

		if (bSuccess && bPieceIsCompressed)
		{
			const bool bHasFilter = CurrentArray.Filter != RUG_ARRAY_FILTER::NONE;
			if (bHasFilter)
				FilteredData.resize(CurrentPiece.ByteCount);

			bSuccess = ZSTD_decompressDCtx(Context, bHasFilter ? FilteredData.data() : Destination, CurrentPiece.ByteCount, CompressedData.data(), CompressedData.size()) == CurrentPiece.ByteCount;
			if (!bSuccess)
			{
				// Damaged data can leave random indices of vertices.
				std::memset(Destination, 0, CurrentPiece.ByteCount);
			}
			else if (bHasFilter)
			{
				RemoveFilter(FilteredData.data(), CurrentPiece.ByteCount, CurrentArray.ValueSize, CurrentArray.ValuesPerElement, Destination);
			}
		}

		if (bSuccess && CurrentArray.Store != nullptr)
			CurrentArray.Store(CurrentPiece.ByteOffset, Destination, CurrentPiece.ByteCount);
	}

	ZSTD_freeDCtx(Context);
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
