#pragma once
#include "../EngineInclude.h"
#include <atomic>
#include <fstream>
#include <functional>
#include <mutex>
using namespace FocalEngine;

// Big arrays of a .rug file. First their positions in the file are collected, then several threads read all of them.
class RUGArrayReader
{
	struct ArrayInFile
	{
		std::function<void()> Allocate;
		std::function<void(size_t ByteOffset, const char* Data, size_t ByteCount)> Store;
		std::function<char*()> GetDestination;
	};

	struct Piece
	{
		size_t ArrayIndex = 0;
		size_t FileOffset = 0;
		size_t ByteOffset = 0;
		size_t ByteCount = 0;
	};

	std::string FilePath;
	std::vector<ArrayInFile> Arrays;
	std::vector<Piece> Pieces;
	std::mutex ReadingMutex;
	std::atomic<uint64_t> TotalReadingTime = 0;
	std::atomic<uint64_t> TotalReadBytes = 0;

	void AddPieces(std::fstream& File, size_t ByteCount);
	bool ReadPieces(FILE* SharedFile, std::atomic<size_t>& NextPieceIndex);
public:
	RUGArrayReader(const std::string& FilePath);

	// The array is stored directly in the vector.
	template <typename ElementType>
	void AddArray(std::fstream& File, std::vector<ElementType>& Destination, size_t ElementCount)
	{
		Arrays.push_back({ [&Destination, ElementCount]() { Destination.resize(ElementCount); }, nullptr, [&Destination]() { return reinterpret_cast<char*>(Destination.data()); } });
		AddPieces(File, ElementCount * sizeof(ElementType));
	}

	// Store is called from several threads, each time with another part of the array.
	void AddArray(std::fstream& File, size_t ByteCount, std::function<void()> Allocate, std::function<void(size_t ByteOffset, const char* Data, size_t ByteCount)> Store);

	bool ReadAll();
};
