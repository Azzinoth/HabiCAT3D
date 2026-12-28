#pragma once
#include "../EngineInclude.h"
#include <atomic>
#include <fstream>
#include <functional>
#include <mutex>
using namespace FocalEngine;

// It is also a multiple of the size of one vertex, one point and one triangle.
const size_t RUG_PIECE_SIZE = 1024 * 1024 / 48 * 48;

enum class RUG_ARRAY_FILTER : uint32_t
{
	NONE = 0,
	// Difference to the same component of the previous element, bytes of all values are grouped by their position in the value.
	DELTA_BYTE_PLANES = 1
};

// Splits the array into pieces that can be decompressed independently.
void WriteCompressedRUGArray(std::fstream& File, const void* Data, size_t ByteCount, size_t ValueSize, size_t ValuesPerElement);

// Big arrays of a .rug file. First their positions in the file are collected, then several threads read all of them.
class RUGArrayReader
{
	struct ArrayInFile
	{
		std::function<void()> Allocate;
		std::function<void(size_t ByteOffset, const char* Data, size_t ByteCount)> Store;
		std::function<char*()> GetDestination;
		RUG_ARRAY_FILTER Filter = RUG_ARRAY_FILTER::NONE;
		size_t ValueSize = 0;
		size_t ValuesPerElement = 0;
	};

	struct Piece
	{
		size_t ArrayIndex = 0;
		size_t FileOffset = 0;
		size_t ByteOffset = 0;
		size_t ByteCount = 0;
		size_t StoredByteCount = 0;
	};

	std::string FilePath;
	bool bCompressed = false;
	std::vector<ArrayInFile> Arrays;
	std::vector<Piece> Pieces;
	std::mutex ReadingMutex;
	std::atomic<uint64_t> TotalReadingTime = 0;
	std::atomic<uint64_t> TotalReadBytes = 0;

	void AddPieces(std::fstream& File, size_t ByteCount);
	bool ReadPieces(FILE* SharedFile, std::atomic<size_t>& NextPieceIndex);
public:
	RUGArrayReader(const std::string& FilePath, bool bCompressed);

	// The array is stored directly in the vector.
	template <typename ElementType>
	void AddArray(std::fstream& File, std::vector<ElementType>& Destination, size_t ElementCount, size_t ValuesPerElement)
	{
		Arrays.push_back({ [&Destination, ElementCount]() { Destination.resize(ElementCount); }, nullptr, [&Destination]() { return reinterpret_cast<char*>(Destination.data()); }, RUG_ARRAY_FILTER::NONE, sizeof(ElementType), ValuesPerElement });
		AddPieces(File, ElementCount * sizeof(ElementType));
	}

	// Store is called from several threads, each time with another part of the array.
	void AddArray(std::fstream& File, size_t ByteCount, size_t ValueSize, size_t ValuesPerElement, std::function<void()> Allocate, std::function<void(size_t ByteOffset, const char* Data, size_t ByteCount)> Store);

	bool ReadAll();
};
