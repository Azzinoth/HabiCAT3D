#include "MeasurementGrid.h"
using namespace FocalEngine;

MeasurementGrid::MeasurementGrid() {}

MeasurementGrid::~MeasurementGrid()
{
	ClearSelection();

	if (GridLinesEntity != nullptr)
	{
		if (GridLinesEntity->HasComponent<FELineComponent>())
			RESOURCE_MANAGER.DeleteFELineCollection(GridLinesEntity->GetComponent<FELineComponent>().GetLineCollection());
		MAIN_SCENE_MANAGER.GetMainScene()->DeleteEntity(GridLinesEntity);
	}

	size_t ThreadCount = THREAD_POOL.GetThreadCount();
	if (bUsingMultiThreading && Data.size() > ThreadCount)
	{
		std::vector<FEUUID> ThreadIDs;
		for (size_t i = 0; i < ThreadCount; i++)
		{
			ThreadIDs.push_back(THREAD_POOL.CreateLightThread());
			THREAD_POOL.ExecuteLightThread(ThreadIDs.back(), [this, i, ThreadCount]() {
				for (size_t j = i; j < Data.size(); j += ThreadCount)
					std::vector<std::vector<GridNode>>().swap(Data[j]);
			});
		}

		for (size_t i = 0; i < ThreadIDs.size(); i++)
		{
			THREAD_POOL.WaitForLightThread(ThreadIDs[i]);
		}

		for (size_t i = 0; i < ThreadIDs.size(); i++)
		{
			THREAD_POOL.RemoveLightThread(ThreadIDs[i]);
		}
	}

	Data.clear();
}

void RunOnRangesInThreads(size_t ElementCount, const std::function<void(size_t FirstIndex, size_t EndIndex)>& Func)
{
	const size_t ThreadCount = std::min<size_t>(THREAD_POOL.GetThreadCount(), ElementCount / 20000 + 1);
	std::vector<FEUUID> ThreadIDs;
	for (size_t i = 0; i < ThreadCount; i++)
	{
		ThreadIDs.push_back(THREAD_POOL.CreateLightThread());
		THREAD_POOL.ExecuteLightThread(ThreadIDs.back(), [&Func, ElementCount, ThreadCount, i]() {
			Func(ElementCount * i / ThreadCount, ElementCount * (i + 1) / ThreadCount);
		});
	}

	for (size_t i = 0; i < ThreadIDs.size(); i++)
		THREAD_POOL.WaitForLightThread(ThreadIDs[i]);

	for (size_t i = 0; i < ThreadIDs.size(); i++)
		THREAD_POOL.RemoveLightThread(ThreadIDs[i]);
}

void MeasurementGrid::InitializeSegment(size_t BeginIndex, size_t EndIndex, glm::ivec3 CellCount, glm::ivec3 FirstCell, FEAABB GridAABB, float CellSize)
{
	const glm::vec3 Start = GridAABB.GetMin();
	for (size_t i = BeginIndex; i < EndIndex; i++)
	{
		Data[i].resize(CellCount.y);
		for (size_t j = 0; j < CellCount.y; j++)
		{
			Data[i][j].resize(CellCount.z);
			for (size_t k = 0; k < CellCount.z; k++)
			{
				// Bounds of a cell are calculated from its index in the whole cube, so they do not depend on which cells are created.
				const size_t IndexInCubeX = i + FirstCell.x;
				const size_t IndexInCubeY = j + FirstCell.y;
				const size_t IndexInCubeZ = k + FirstCell.z;
				glm::vec3 CurrentAABBMin = Start + glm::vec3(CellSize * IndexInCubeX, CellSize * IndexInCubeY, CellSize * IndexInCubeZ);
				Data[i][j][k].AABB = FEAABB(CurrentAABBMin, CurrentAABBMin + glm::vec3(CellSize));
			}
		}
	}
}

void MeasurementGrid::Init(FEAABB AABB, const float ResolutionInM)
{
	TIME.BeginTimeStamp("Measurement grid Generation");

	const glm::vec3 Center = AABB.GetCenter();
	int AdditionalDimensions = 0;
	int Dimensions = 1;

	if (ResolutionInM > 0)
	{
		AdditionalDimensions = 2;
		const int MinDimensions = static_cast<int>(AABB.GetLongestAxisLength() / ResolutionInM);
		Dimensions = MinDimensions + AdditionalDimensions;

		if (Dimensions < 1 || Dimensions > 1024)
			return;
	}

	FEAABB GridAABB;
	if (ResolutionInM > 0.0f)
	{
		GridAABB = FEAABB(Center - glm::vec3(ResolutionInM * Dimensions / 2.0f), Center + glm::vec3(ResolutionInM * Dimensions / 2.0f));
	}
	else
	{
		GridAABB = FEAABB(Center - glm::vec3(AABB.GetLongestAxisLength() / 2.0f), Center + glm::vec3(AABB.GetLongestAxisLength() / 2.0f));
	}

	float CellSize;
	if (ResolutionInM > 0)
	{
		CellSize = ResolutionInM;
	}
	else
	{
		CellSize = GridAABB.GetLongestAxisLength();
	}

	// Grid is a cube, but only its cells that can touch the object are created, all other cells would stay empty.
	glm::ivec3 FirstCell = glm::ivec3(0);
	glm::ivec3 CellCount = glm::ivec3(Dimensions);
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ResolutionInM > 0.0f && ActiveObject != nullptr && ActiveObject->GetAnalysisData() != nullptr)
	{
		FEAABB ObjectAABB = ActiveObject->GetAnalysisData()->GetAABB();
		for (int Axis = 0; Axis < 3; Axis++)
		{
			// One more cell on each side, because cell that only touches the object also takes its triangles or points.
			int First = static_cast<int>(std::floor((ObjectAABB.GetMin()[Axis] - GridAABB.GetMin()[Axis]) / CellSize)) - 1;
			int Last = static_cast<int>(std::floor((ObjectAABB.GetMax()[Axis] - GridAABB.GetMin()[Axis]) / CellSize)) + 1;
			First = std::clamp(First, 0, Dimensions - 1);
			Last = std::clamp(Last, First, Dimensions - 1);

			FirstCell[Axis] = First;
			CellCount[Axis] = Last - First + 1;
		}
	}

	Data.resize(CellCount.x);
	if (bUsingMultiThreading)
	{
		size_t ThreadCount = std::thread::hardware_concurrency();
		// Using dedicated threads instead of the thread pool to make less changes to the existing code
		std::vector<std::thread> Threads(ThreadCount);

		size_t ChunkSize = CellCount.x / ThreadCount;  // Divide the work into chunks per thread
		for (size_t i = 0; i < ThreadCount; ++i)
		{
			size_t Start = i * ChunkSize;
			size_t End = (i + 1) * ChunkSize;
			if (i == ThreadCount - 1)
				End = CellCount.x;  // Make sure the last thread covers all remaining elements

			Threads[i] = std::thread([=]() {
				InitializeSegment(Start, End, CellCount, FirstCell, GridAABB, CellSize);
			});
		}

		// Wait for all threads to finish
		for (auto& CurrentThread : Threads)
			CurrentThread.join();
	}
	else
	{
		InitializeSegment(0, CellCount.x, CellCount, FirstCell, GridAABB, CellSize);
	}
}

// Cells with the same index along an axis have the same bounds along that axis.
struct CellsBoundsAlongAxes
{
	std::vector<float> MinX, MaxX, MinY, MaxY, MinZ, MaxZ;
	// Position strictly inside of such range is not in neighbour cells along the axis.
	std::vector<glm::vec2> OwnRangeX, OwnRangeY, OwnRangeZ;

	CellsBoundsAlongAxes(std::vector<std::vector<std::vector<GridNode>>>& Data)
	{
		for (size_t i = 0; i < Data.size(); i++)
		{
			MinX.push_back(Data[i][0][0].AABB.GetMin().x);
			MaxX.push_back(Data[i][0][0].AABB.GetMax().x);
		}

		for (size_t j = 0; j < Data[0].size(); j++)
		{
			MinY.push_back(Data[0][j][0].AABB.GetMin().y);
			MaxY.push_back(Data[0][j][0].AABB.GetMax().y);
		}

		for (size_t k = 0; k < Data[0][0].size(); k++)
		{
			MinZ.push_back(Data[0][0][k].AABB.GetMin().z);
			MaxZ.push_back(Data[0][0][k].AABB.GetMax().z);
		}

		OwnRangeX = GetOwnRanges(MinX, MaxX);
		OwnRangeY = GetOwnRanges(MinY, MaxY);
		OwnRangeZ = GetOwnRanges(MinZ, MaxZ);
	}

	static std::vector<glm::vec2> GetOwnRanges(const std::vector<float>& Min, const std::vector<float>& Max)
	{
		std::vector<glm::vec2> Result;
		for (size_t i = 0; i < Min.size(); i++)
		{
			Result.push_back(glm::vec2(i > 0 ? std::max(Min[i], Max[i - 1]) : Min[i],
									   i + 1 < Min.size() ? std::min(Max[i], Min[i + 1]) : Max[i]));
		}

		return Result;
	}

	bool IsOnlyInCell(const glm::vec3& Point, const glm::ivec3& Cell) const
	{
		return static_cast<size_t>(Cell.x) < OwnRangeX.size() && Point.x > OwnRangeX[Cell.x].x && Point.x < OwnRangeX[Cell.x].y &&
			   static_cast<size_t>(Cell.y) < OwnRangeY.size() && Point.y > OwnRangeY[Cell.y].x && Point.y < OwnRangeY[Cell.y].y &&
			   static_cast<size_t>(Cell.z) < OwnRangeZ.size() && Point.z > OwnRangeZ[Cell.z].x && Point.z < OwnRangeZ[Cell.z].y;
	}
};

// Counts elements of cells in their UserData. Neighbour elements are usually in the same cell, so they are added to it together.
struct CellElementCounter
{
	GridNode* LastCell = nullptr;
	double CountedElements = 0.0;

	~CellElementCounter() { AddToLastCell(); }

	void AddToLastCell()
	{
		if (LastCell != nullptr)
			std::atomic_ref<double>(LastCell->UserData).fetch_add(CountedElements, std::memory_order_relaxed);
		CountedElements = 0.0;
	}

	void Count(GridNode& Cell)
	{
		if (LastCell != &Cell)
		{
			AddToLastCell();
			LastCell = &Cell;
		}
		CountedElements++;
	}
};

void MeasurementGrid::AddElementToTasks(std::vector<GridUpdateTask>& Tasks, size_t FirstIndex, size_t SecondIndex, size_t ThirdIndex, int ElementIndex)
{
	if (!Tasks.empty())
	{
		GridUpdateTask& LastTask = Tasks.back();
		if (LastTask.GetLastElement() + 1 == ElementIndex && LastTask.AdditionalElementCount < 7 &&
			LastTask.FirstIndex == FirstIndex && LastTask.SecondIndex == SecondIndex && LastTask.ThirdIndex == ThirdIndex)
		{
			LastTask.AdditionalElementCount++;
			return;
		}
	}

	Tasks.push_back(GridUpdateTask{ FirstIndex, SecondIndex, ThirdIndex, static_cast<uint64_t>(ElementIndex), 0 });
}

void MeasurementGrid::FillGridWithTrianglesDataThread(void* InputData, void* OutputData)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	MeshAnalysisData* CurrentMeshAnalysisData = ActiveObject->GetMeshAnalysisData();
	if (CurrentMeshAnalysisData == nullptr)
		return;

	GridThreadData* Input = reinterpret_cast<GridThreadData*>(InputData);
	std::vector<GridUpdateTask>* Output = reinterpret_cast<std::vector<GridUpdateTask>*>(OutputData);

	const float CellSize = Data[0][0][0].AABB.GetLongestAxisLength();
	const glm::vec3 GridMin = Data[0][0][0].AABB.GetMin();
	const glm::vec3 GridMax = Data.back().back().back().AABB.GetMax();
	const CellsBoundsAlongAxes CellsBounds(Data);

	const size_t TriangleCount = static_cast<size_t>(Input->LastIndexInArray - Input->FirstIndexInArray + 1);
	CellElementCounter Counter;
	std::vector<GridUpdateTask> Tasks;
	Tasks.reserve(TriangleCount / 2);
	auto AddTriangle = [&](size_t i, size_t j, size_t k, int TriangleIndex) {
		AddElementToTasks(Tasks, i, j, k, TriangleIndex);
		if (bOnlyCountElements)
			Counter.Count(Data[i][j][k]);
	};

	for (int l = Input->FirstIndexInArray; l <= Input->LastIndexInArray; l++)
	{
		const std::array<glm::dvec3, 3> CurrentTriangle = CurrentMeshAnalysisData->Triangles[l];
		const glm::vec3 FirstVertex = CurrentTriangle[0], SecondVertex = CurrentTriangle[1], ThirdVertex = CurrentTriangle[2];
		const glm::vec3 TriangleMin = glm::min(glm::min(FirstVertex, SecondVertex), ThirdVertex);
		const glm::vec3 TriangleMax = glm::max(glm::max(FirstVertex, SecondVertex), ThirdVertex);

		// Most of triangles are completely inside of one cell.
		const glm::ivec3 FirstCell = glm::ivec3((TriangleMin - GridMin) / CellSize);
		if (CellsBounds.IsOnlyInCell(TriangleMin, FirstCell) && CellsBounds.IsOnlyInCell(TriangleMax, FirstCell))
		{
			AddTriangle(FirstCell.x, FirstCell.y, FirstCell.z, l);
			continue;
		}

		int XEnd = static_cast<int>(Data.size());

		float Distance = std::abs(TriangleMin.x - GridMin.x);
		int XBegin = static_cast<int>(Distance / CellSize) - 1;
		if (XBegin < 0)
			XBegin = 0;

		Distance = std::abs(TriangleMax.x - GridMax.x);
		XEnd -= static_cast<int>(Distance / CellSize);
		XEnd++;
		if (XEnd > Data.size())
			XEnd = static_cast<int>(Data.size());

		int YEnd = static_cast<int>(Data[0].size());

		Distance = std::abs(TriangleMin.y - GridMin.y);
		int YBegin = static_cast<int>(Distance / CellSize) - 1;
		if (YBegin < 0)
			YBegin = 0;

		Distance = std::abs(TriangleMax.y - GridMax.y);
		YEnd -= static_cast<int>(Distance / CellSize);
		YEnd++;
		if (YEnd > Data[0].size())
			YEnd = static_cast<int>(Data[0].size());

		int ZEnd = static_cast<int>(Data[0][0].size());

		Distance = std::abs(TriangleMin.z - GridMin.z);
		int ZBegin = static_cast<int>(Distance / CellSize) - 1;
		if (ZBegin < 0)
			ZBegin = 0;

		Distance = std::abs(TriangleMax.z - GridMax.z);
		ZEnd -= static_cast<int>(Distance / CellSize);
		ZEnd++;
		if (ZEnd > Data[0][0].size())
			ZEnd = static_cast<int>(Data[0][0].size());

		for (size_t i = XBegin; i < XEnd; i++)
		{
			if (CellsBounds.MaxX[i] < TriangleMin.x || CellsBounds.MinX[i] > TriangleMax.x)
				continue;

			for (size_t j = YBegin; j < YEnd; j++)
			{
				if (CellsBounds.MaxY[j] < TriangleMin.y || CellsBounds.MinY[j] > TriangleMax.y)
					continue;

				for (size_t k = ZBegin; k < ZEnd; k++)
				{
					if (CellsBounds.MaxZ[k] < TriangleMin.z || CellsBounds.MinZ[k] > TriangleMax.z)
						continue;

					if (GEOMETRY.IsAABBIntersectTriangle(Data[i][j][k].AABB, CurrentTriangle))
						AddTriangle(i, j, k, l);
				}
			}
		}
	}

	*Output = std::move(Tasks);
}

void MeasurementGrid::FillCellsWithTriangleInfo()
{
	TIME.BeginTimeStamp("Fill cells with triangle info");

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	MeshAnalysisData* CurrentMeshAnalysisData = ActiveObject->GetMeshAnalysisData();
	if (CurrentMeshAnalysisData == nullptr)
		return;

	if (bUsingMultiThreading)
	{
		int LocalThreadCount = THREAD_POOL.GetThreadCount();
		int NumberOfTrianglesPerThread = static_cast<int>(CurrentMeshAnalysisData->Triangles.size() / LocalThreadCount);
		
		if (LocalThreadCount > NumberOfTrianglesPerThread)
		{
			LocalThreadCount = 1;
			NumberOfTrianglesPerThread = static_cast<int>(CurrentMeshAnalysisData->Triangles.size());
		}

		std::vector<FEUUID> ThreadIDs;
		std::vector<GridThreadData*> ThreadData;
		TriangleTasks.resize(LocalThreadCount);

		for (int i = 0; i < LocalThreadCount; i++)
		{
			GridThreadData* NewThreadData = new GridThreadData();
			ThreadData.push_back(NewThreadData);
			NewThreadData->FirstIndexInArray = i * NumberOfTrianglesPerThread + 1;

			if (i == 0)
				NewThreadData->FirstIndexInArray = 0;

			if (i == LocalThreadCount - 1)
				NewThreadData->LastIndexInArray = static_cast<int>(CurrentMeshAnalysisData->Triangles.size() - 1);
			else
				NewThreadData->LastIndexInArray = (i + 1) * NumberOfTrianglesPerThread;

			std::vector<GridUpdateTask>* OutputTasks = &TriangleTasks[i];

			ThreadIDs.push_back(THREAD_POOL.CreateLightThread());
			THREAD_POOL.ExecuteLightThread(ThreadIDs.back(), [=]() {
				FillGridWithTrianglesDataThread(NewThreadData, OutputTasks);
			});
		}

		for (size_t i = 0; i < ThreadIDs.size(); i++)
		{
			THREAD_POOL.WaitForLightThread(ThreadIDs[i]);
		}

		for (size_t i = 0; i < ThreadIDs.size(); i++)
		{
			THREAD_POOL.RemoveLightThread(ThreadIDs[i]);
		}

		for (size_t i = 0; i < ThreadData.size(); i++)
		{
			delete ThreadData[i];
		}

		// Each thread fills only its own slices of the grid and reads tasks in the same order, so order of triangles in cells does not change.
		std::vector<int> SliceToThreadIndex(Data.size());
		for (size_t i = 0; i < SliceToThreadIndex.size(); i++)
			SliceToThreadIndex[i] = static_cast<int>(i % LocalThreadCount);

		std::vector<FEUUID> MergeThreadIDs;
		for (int ThreadIndex = 0; ThreadIndex < LocalThreadCount && !bOnlyCountElements; ThreadIndex++)
		{
			MergeThreadIDs.push_back(THREAD_POOL.CreateLightThread());
			THREAD_POOL.ExecuteLightThread(MergeThreadIDs.back(), [&, ThreadIndex]() {
				for (size_t i = 0; i < TriangleTasks.size(); i++)
				{
					for (const GridUpdateTask& Task : TriangleTasks[i])
					{
						if (SliceToThreadIndex[Task.FirstIndex] != ThreadIndex)
							continue;

						std::vector<int>& TrianglesInCell = Data[Task.FirstIndex][Task.SecondIndex][Task.ThirdIndex].TrianglesInCell;
						for (int Element = Task.GetFirstElement(); Element <= Task.GetLastElement(); Element++)
							TrianglesInCell.push_back(Element);
					}
				}
			});
		}

		for (size_t i = 0; i < MergeThreadIDs.size(); i++)
		{
			THREAD_POOL.WaitForLightThread(MergeThreadIDs[i]);
		}

		for (size_t i = 0; i < MergeThreadIDs.size(); i++)
		{
			THREAD_POOL.RemoveLightThread(MergeThreadIDs[i]);
		}
	}
	else
	{
		const float CellSize = Data[0][0][0].AABB.GetLongestAxisLength();
		const glm::vec3 GridMin = Data[0][0][0].AABB.GetMin();
		const glm::vec3 GridMax = Data.back().back().back().AABB.GetMax();

		DebugTotalTrianglesInCells = 0;
		TriangleTasks.resize(1);

		for (int l = 0; l < CurrentMeshAnalysisData->Triangles.size(); l++)
		{
			FEAABB TriangleAABB = FEAABB(CurrentMeshAnalysisData->Triangles[l]);

			int XEnd = static_cast<int>(Data.size());

			float Distance = static_cast<float>(sqrt(pow(TriangleAABB.GetMin().x - GridMin.x, 2.0)));
			int XBegin = static_cast<int>(Distance / CellSize) - 1;
			if (XBegin < 0)
				XBegin = 0;

			Distance = static_cast<float>(sqrt(pow(TriangleAABB.GetMax().x - GridMax.x, 2.0)));
			XEnd -= static_cast<int>(Distance / CellSize);
			XEnd++;
			if (XEnd > Data.size())
				XEnd = static_cast<int>(Data.size());

			for (size_t i = XBegin; i < XEnd; i++)
			{
				int YEnd = static_cast<int>(Data[0].size());

				Distance = static_cast<float>(sqrt(pow(TriangleAABB.GetMin().y - GridMin.y, 2.0)));
				int YBegin = static_cast<int>(Distance / CellSize) - 1;
				if (YBegin < 0)
					YBegin = 0;

				Distance = static_cast<float>(sqrt(pow(TriangleAABB.GetMax().y - GridMax.y, 2.0)));
				YEnd -= static_cast<int>(Distance / CellSize);
				YEnd++;
				if (YEnd > Data[0].size())
					YEnd = static_cast<int>(Data[0].size());

				for (size_t j = YBegin; j < YEnd; j++)
				{
					int ZEnd = static_cast<int>(Data[0][0].size());

					Distance = static_cast<float>(sqrt(pow(TriangleAABB.GetMin().z - GridMin.z, 2.0)));
					int ZBegin = static_cast<int>(Distance / CellSize) - 1;
					if (ZBegin < 0)
						ZBegin = 0;

					Distance = static_cast<float>(sqrt(pow(TriangleAABB.GetMax().z - GridMax.z, 2.0)));
					ZEnd -= static_cast<int>(Distance / CellSize);
					ZEnd++;
					if (ZEnd > Data[0][0].size())
						ZEnd = static_cast<int>(Data[0][0].size());

					for (size_t k = ZBegin; k < ZEnd; k++)
					{
						if (Data[i][j][k].AABB.AABBIntersect(TriangleAABB))
						{
							if (GEOMETRY.IsAABBIntersectTriangle(Data[i][j][k].AABB, CurrentMeshAnalysisData->Triangles[l]))
							{
								Data[i][j][k].TrianglesInCell.push_back(l);
								AddElementToTasks(TriangleTasks[0], i, j, k, l);
								DebugTotalTrianglesInCells++;
							}
						}
					}
				}
			}
		}
	}

	TimeTakenFillCellsWithTriangleInfo = static_cast<float>(TIME.EndTimeStamp("Fill cells with triangle info"));
}

void MeasurementGrid::FillGridWithPointsDataThread(void* InputData, void* OutputData)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	PointCloudAnalysisData* CurrentPointCloudAnalysisData = ActiveObject->GetPointCloudAnalysisData();
	if (CurrentPointCloudAnalysisData == nullptr)
		return;

	GridThreadData* Input = reinterpret_cast<GridThreadData*>(InputData);
	std::vector<GridUpdateTask>* Output = reinterpret_cast<std::vector<GridUpdateTask>*>(OutputData);

	const float CellSize = Data[0][0][0].AABB.GetLongestAxisLength();
	const glm::vec3 GridMin = Data[0][0][0].AABB.GetMin();
	const glm::vec3 GridMax = Data.back().back().back().AABB.GetMax();
	const CellsBoundsAlongAxes CellsBounds(Data);
	const glm::ivec3 CellCount = glm::ivec3(Data.size(), Data[0].size(), Data[0][0].size());

	const size_t PointCount = static_cast<size_t>(Input->LastIndexInArray - Input->FirstIndexInArray + 1);
	const bool bCountPoints = Output != nullptr && bOnlyCountElements;
	CellElementCounter Counter;
	if (Output != nullptr && !bCountPoints)
		Output->reserve(PointCount + PointCount / 64 + 64);

	for (int l = Input->FirstIndexInArray; l <= Input->LastIndexInArray; l++)
	{
		glm::vec3 CurrentPoint = glm::vec3(CurrentPointCloudAnalysisData->RawPointCloudData[l].X, CurrentPointCloudAnalysisData->RawPointCloudData[l].Y, CurrentPointCloudAnalysisData->RawPointCloudData[l].Z);
		float SumOfCellValues = 0.0f;
		int CellsWithPoint = 0;

		glm::ivec3 Begin = glm::ivec3((CurrentPoint - GridMin) / CellSize);
		glm::ivec3 End = Begin + 1;
		// Only points on borders of cells can be in several cells.
		if (!CellsBounds.IsOnlyInCell(CurrentPoint, Begin))
		{
			Begin = glm::max(Begin - 1, 0);
			End = glm::min(Begin + 3, CellCount);
		}

		for (int i = Begin.x; i < End.x; i++)
		{
			if (CurrentPoint.x < CellsBounds.MinX[i] || CurrentPoint.x > CellsBounds.MaxX[i])
				continue;

			for (int j = Begin.y; j < End.y; j++)
			{
				if (CurrentPoint.y < CellsBounds.MinY[j] || CurrentPoint.y > CellsBounds.MaxY[j])
					continue;

				for (int k = Begin.z; k < End.z; k++)
				{
					if (CurrentPoint.z < CellsBounds.MinZ[k] || CurrentPoint.z > CellsBounds.MaxZ[k])
						continue;

					if (bCountPoints)
					{
						Counter.Count(Data[i][j][k]);
					}
					else if (Output != nullptr)
					{
						AddElementToTasks(*Output, i, j, k, l);
					}
					else
					{
						SumOfCellValues += static_cast<float>(Data[i][j][k].UserData);
						CellsWithPoint++;
					}
				}
			}
		}

		if (CellsWithPoint > 0)
			Input->ElementValues[l - Input->FirstIndexInArray] = SumOfCellValues / CellsWithPoint;
	}
}

void MeasurementGrid::FillCellsWithPointInfo()
{
	bTriangleMode = false;
	TIME.BeginTimeStamp("Fill cells with points info");

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	PointCloudAnalysisData* CurrentPointCloudAnalysisData = ActiveObject->GetPointCloudAnalysisData();
	if (CurrentPointCloudAnalysisData == nullptr)
		return;

	if (bUsingMultiThreading)
	{
		int LocalThreadCount = THREAD_POOL.GetThreadCount();
		int NumberOfPointsPerThread = static_cast<int>(CurrentPointCloudAnalysisData->RawPointCloudData.size() / LocalThreadCount);

		if (LocalThreadCount > NumberOfPointsPerThread)
		{
			LocalThreadCount = 1;
			NumberOfPointsPerThread = static_cast<int>(CurrentPointCloudAnalysisData->RawPointCloudData.size());
		}

		std::vector<FEUUID> ThreadIDs;
		std::vector<GridThreadData*> ThreadData;
		std::vector<std::vector<GridUpdateTask>*> AllOutputTasks;

		for (int i = 0; i < LocalThreadCount; i++)
		{
			GridThreadData* NewThreadData = new GridThreadData();
			ThreadData.push_back(NewThreadData);
			NewThreadData->FirstIndexInArray = i * NumberOfPointsPerThread + 1;

			if (i == 0)
				NewThreadData->FirstIndexInArray = 0;

			if (i == LocalThreadCount - 1)
				NewThreadData->LastIndexInArray = static_cast<int>(CurrentPointCloudAnalysisData->RawPointCloudData.size() - 1);
			else
				NewThreadData->LastIndexInArray = (i + 1) * NumberOfPointsPerThread;

			std::vector<GridUpdateTask>* OutputTasks = new std::vector<GridUpdateTask>();
			AllOutputTasks.push_back(OutputTasks);

			ThreadIDs.push_back(THREAD_POOL.CreateLightThread());
			THREAD_POOL.ExecuteLightThread(ThreadIDs.back(), [=]() {
				FillGridWithPointsDataThread(NewThreadData, OutputTasks);
			});
		}

		for (size_t i = 0; i < ThreadIDs.size(); i++)
		{
			THREAD_POOL.WaitForLightThread(ThreadIDs[i]);
		}

		for (size_t i = 0; i < ThreadIDs.size(); i++)
		{
			THREAD_POOL.RemoveLightThread(ThreadIDs[i]);
		}

		for (size_t i = 0; i < ThreadData.size(); i++)
		{
			delete ThreadData[i];
		}

		// Each thread fills only its own slices of the grid and reads tasks in the same order, so order of points in cells does not change.
		std::vector<int> SliceToThreadIndex(Data.size());
		for (size_t i = 0; i < SliceToThreadIndex.size(); i++)
			SliceToThreadIndex[i] = static_cast<int>(i % LocalThreadCount);

		std::vector<FEUUID> MergeThreadIDs;
		for (int ThreadIndex = 0; ThreadIndex < LocalThreadCount && !bOnlyCountElements; ThreadIndex++)
		{
			MergeThreadIDs.push_back(THREAD_POOL.CreateLightThread());
			THREAD_POOL.ExecuteLightThread(MergeThreadIDs.back(), [&, ThreadIndex]() {
				for (size_t i = 0; i < AllOutputTasks.size(); i++)
				{
					for (const GridUpdateTask& Task : *AllOutputTasks[i])
					{
						if (SliceToThreadIndex[Task.FirstIndex] == ThreadIndex)
							Data[Task.FirstIndex][Task.SecondIndex][Task.ThirdIndex].AddPoints(Task.GetFirstElement(), Task.GetLastElement() - Task.GetFirstElement() + 1);
					}
				}
			});
		}

		for (size_t i = 0; i < MergeThreadIDs.size(); i++)
		{
			THREAD_POOL.WaitForLightThread(MergeThreadIDs[i]);
		}

		for (size_t i = 0; i < MergeThreadIDs.size(); i++)
		{
			THREAD_POOL.RemoveLightThread(MergeThreadIDs[i]);
		}

		for (size_t i = 0; i < AllOutputTasks.size(); i++)
		{
			delete AllOutputTasks[i];
		}

		AllOutputTasks.clear();
	}
	else
	{
		const float CellSize = Data[0][0][0].AABB.GetLongestAxisLength();
		const glm::vec3 GridMin = Data[0][0][0].AABB.GetMin();
		const glm::vec3 GridMax = Data.back().back().back().AABB.GetMax();

		DebugTotalPointsInCells = 0;
		for (int l = 0; l < CurrentPointCloudAnalysisData->RawPointCloudData.size(); l++)
		{
			glm::vec3 CurrentPoint = glm::vec3(CurrentPointCloudAnalysisData->RawPointCloudData[l].X, CurrentPointCloudAnalysisData->RawPointCloudData[l].Y, CurrentPointCloudAnalysisData->RawPointCloudData[l].Z);

			int XEnd = static_cast<int>(Data.size());

			float Distance = CurrentPoint.x - GridMin.x;
			int XBegin = static_cast<int>(Distance / CellSize) - 2;
			if (XBegin < 0)
				XBegin = 0;

			XEnd = XBegin + 3;
			if (XEnd > Data.size())
				XEnd = static_cast<int>(Data.size());

			for (size_t i = XBegin; i < XEnd; i++)
			{
				int YEnd = static_cast<int>(Data[0].size());

				Distance = CurrentPoint.y - GridMin.y;
				int YBegin = static_cast<int>(Distance / CellSize) - 2;
				if (YBegin < 0)
					YBegin = 0;

				YEnd = YBegin + 3;
				if (YEnd > Data[0].size())
					YEnd = static_cast<int>(Data[0].size());

				for (size_t j = YBegin; j < YEnd; j++)
				{
					int ZEnd = static_cast<int>(Data[0][0].size());

					Distance = CurrentPoint.z - GridMin.z;
					int ZBegin = static_cast<int>(Distance / CellSize) - 2;
					if (ZBegin < 0)
						ZBegin = 0;

					ZEnd = ZBegin + 3;
					if (ZEnd > Data[0][0].size())
						ZEnd = static_cast<int>(Data[0][0].size());

					for (size_t k = ZBegin; k < ZEnd; k++)
					{
						if (Data[i][j][k].AABB.ContainsPoint(CurrentPoint))
						{
							Data[i][j][k].AddPoints(l, 1);
							DebugTotalPointsInCells++;
						}
					}
				}
			}
		}
	}

	TimeTakenFillCellsWithTriangleInfo = static_cast<float>(TIME.EndTimeStamp("Fill cells with points info"));
}

void MeasurementGrid::MouseClick(const double MouseX, const double MouseY, const glm::mat4 TransformMat)
{
	glm::vec3 SelectedCellCandidate = glm::vec3(-1.0);

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
	{
		InternalSetSelectedCell(SelectedCellCandidate);
		return;
	}

	FEEntity* CurrentEntity = ActiveObject->GetEntity();
	if (CurrentEntity == nullptr)
	{
		InternalSetSelectedCell(SelectedCellCandidate);
		return;
	}

	float DistanceToCell = 999999.0f;
	float LastDistanceToCell = 999999.0f;
	for (size_t i = 0; i < Data.size(); i++)
	{
		for (size_t j = 0; j < Data[i].size(); j++)
		{
			for (size_t k = 0; k < Data[i][j].size(); k++)
			{
				if (!Data[i][j][k].bWasRenderedLastFrame)
					continue;

				FEAABB FinalAABB = Data[i][j][k].AABB.Transform(TransformMat).Transform(CurrentEntity->GetComponent<FETransformComponent>().GetWorldMatrix());
				if (FinalAABB.RayIntersect(MAIN_SCENE_MANAGER.GetMainCamera()->GetComponent<FETransformComponent>().GetPosition(FE_WORLD_SPACE), MAIN_SCENE_MANAGER.GetMouseRayDirection(), DistanceToCell))
				{
					if (LastDistanceToCell > DistanceToCell)
					{
						LastDistanceToCell = DistanceToCell;
						SelectedCellCandidate = glm::vec3(i, j, k);
					}
				}
			}
		}
	}

	if (DistanceToCell != 999999.0f)
	{
		InternalSetSelectedCell(SelectedCellCandidate);
		return;
	}

	InternalSetSelectedCell(glm::vec3(-1.0));
}

void MeasurementGrid::ClearSelection()
{
	InternalSetSelectedCell(glm::vec3(-1.0));
}

void MeasurementGrid::CalculateTriangleValues(const GridThreadData& TriangleRange)
{
	for (const std::vector<GridUpdateTask>& Tasks : TriangleTasks)
	{
		// Tasks of one triangle are next to each other.
		int LastTriangle = -1;
		float SumOfCellValues = 0.0f;
		int CellsWithTriangle = 0;
		auto Task = std::partition_point(Tasks.begin(), Tasks.end(), [&](const GridUpdateTask& CurrentTask) { return CurrentTask.GetLastElement() < TriangleRange.FirstIndexInArray; });
		for (; Task != Tasks.end() && Task->GetFirstElement() <= TriangleRange.LastIndexInArray; ++Task)
		{
			const float CellValue = static_cast<float>(Data[Task->FirstIndex][Task->SecondIndex][Task->ThirdIndex].UserData);
			const int FirstTriangle = std::max(Task->GetFirstElement(), TriangleRange.FirstIndexInArray);
			for (int Triangle = FirstTriangle; Triangle <= std::min(Task->GetLastElement(), TriangleRange.LastIndexInArray); Triangle++)
			{
				if (Triangle != LastTriangle)
				{
					LastTriangle = Triangle;
					SumOfCellValues = 0.0f;
					CellsWithTriangle = 0;
				}

				SumOfCellValues += CellValue;
				CellsWithTriangle++;
				TriangleRange.ElementValues[Triangle - TriangleRange.FirstIndexInArray] = SumOfCellValues / CellsWithTriangle;
			}
		}
	}
}

size_t MeasurementGrid::GetElementCount()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return 0;

	if (bTriangleMode)
		return ActiveObject->GetMeshAnalysisData() == nullptr ? 0 : ActiveObject->GetMeshAnalysisData()->Triangles.size();

	return ActiveObject->GetPointCloudAnalysisData() == nullptr ? 0 : ActiveObject->GetPointCloudAnalysisData()->RawPointCloudData.size();
}

void MeasurementGrid::RunOnElementValues(const std::function<void(size_t FirstIndex, const std::vector<float>& Values)>& Func)
{
	RunOnRangesInThreads(GetElementCount(), [&](size_t FirstIndex, size_t EndIndex) {
		const size_t BlockSize = 32768;
		std::vector<float> Values;
		for (size_t BlockBegin = FirstIndex; BlockBegin < EndIndex; BlockBegin += BlockSize)
		{
			// Element that is not in any cell has value 0.
			Values.assign(std::min(BlockSize, EndIndex - BlockBegin), 0.0f);

			GridThreadData Block;
			Block.FirstIndexInArray = static_cast<int>(BlockBegin);
			Block.LastIndexInArray = static_cast<int>(BlockBegin + Values.size() - 1);
			Block.ElementValues = Values.data();
			if (bTriangleMode)
			{
				CalculateTriangleValues(Block);
			}
			else
			{
				FillGridWithPointsDataThread(&Block, nullptr);
			}

			Func(BlockBegin, Values);
		}
	});
}

void MeasurementGrid::UpdateLineRepresentation()
{
	if (APPLICATION.GetConsoleWindow() != nullptr)
		return;

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	MeshAnalysisData* CurrentMeshAnalysisData = ActiveObject->GetMeshAnalysisData();
	if (CurrentMeshAnalysisData == nullptr && ActiveObject->GetType() == DATA_SOURCE_TYPE::MESH)
		return;

	FEEntity* CurrentEntity = ActiveObject->GetEntity();
	if (CurrentEntity == nullptr)
		return;

	std::vector<FELine> LinesToRender;
	for (size_t i = 0; i < Data.size(); i++)
	{
		for (size_t j = 0; j < Data[i].size(); j++)
		{
			for (size_t k = 0; k < Data[i][j].size(); k++)
			{
				bool bNeedToRender = false;
				Data[i][j][k].bWasRenderedLastFrame = false;

				bool bHaveGeometryInCell = ActiveObject->GetType() == DATA_SOURCE_TYPE::MESH ? !Data[i][j][k].TrianglesInCell.empty() : Data[i][j][k].PointCount != 0;
				if ((bHaveGeometryInCell || RenderingMode == 2) && 	RenderingMode != 0)
					bNeedToRender = true;

				if (bNeedToRender)
				{
					glm::vec3 Color = glm::vec3(0.1f, 0.6f, 0.1f);
					if (Data[i][j][k].bSelected)
						Color = glm::vec3(0.9f, 0.1f, 0.1f);

					std::vector<FELine> AABBLines = GEOMETRY.GetAABBEdges(Data[i][j][k].AABB);
					for (size_t i = 0; i < AABBLines.size(); i++)
					{
						AABBLines[i].Color = Color;
						AABBLines[i].Width = 0.2f;
						LinesToRender.push_back(AABBLines[i]);
					}
					Data[i][j][k].bWasRenderedLastFrame = true;

					if (bShowTrianglesInCells && Data[i][j][k].bSelected)
					{
						for (size_t l = 0; l < Data[i][j][k].TrianglesInCell.size(); l++)
						{
							const auto CurrentTriangle = CurrentMeshAnalysisData->Triangles[Data[i][j][k].TrianglesInCell[l]];
							LinesToRender.push_back(FELine(CurrentTriangle[0], CurrentTriangle[1], glm::vec3(1.0f, 1.0f, 0.0f), 0.2f));
							LinesToRender.push_back(FELine(CurrentTriangle[0], CurrentTriangle[2], glm::vec3(1.0f, 1.0f, 0.0f), 0.2f));
							LinesToRender.push_back(FELine(CurrentTriangle[1], CurrentTriangle[2], glm::vec3(1.0f, 1.0f, 0.0f), 0.2f));
						}
					}
				}
			}
		}
	}
	
	if (LinesToRender.empty())
	{
		MAIN_SCENE_MANAGER.ClearLinesFromEntity(GridLinesEntity);
		return;
	}

	MAIN_SCENE_MANAGER.AddLinesToEntity(&GridLinesEntity, LinesToRender);
	if (GridLinesEntity != nullptr && GridLinesEntity->GetParentEntity() != CurrentEntity)
		CurrentEntity->AttachChild(GridLinesEntity, false);
}

void MeasurementGrid::RunOnAllNodes(std::function<void(GridNode* CurrentNode)> Func)
{
	if (Func == nullptr)
		return;

	for (size_t i = 0; i < Data.size(); i++)
	{
		for (size_t j = 0; j < Data[i].size(); j++)
		{
			for (size_t k = 0; k < Data[i][j].size(); k++)
			{
				Func(&Data[i][j][k]);
			}
		}
	}

	CELL_FUNCTION_MEMORY = CellFunctionMemory();
}

bool MeasurementGrid::IsInTriangleMode()
{
	return bTriangleMode;
}

void MeasurementGrid::InternalSetSelectedCell(glm::vec3 NewSelectedCell)
{
	// Without a selected cell there is nothing to reset.
	if (SelectedCell != glm::vec3(-1.0))
	{
		for (size_t i = 0; i < Data.size(); i++)
		{
			for (size_t j = 0; j < Data[i].size(); j++)
			{
				for (size_t k = 0; k < Data[i][j].size(); k++)
				{
					Data[i][j][k].bSelected = false;
				}
			}
		}
	}

	SelectedCell = NewSelectedCell;

	if (NewSelectedCell.x >= 0 && NewSelectedCell.y >= 0 && NewSelectedCell.z >= 0 &&
		NewSelectedCell.x < Data.size() && NewSelectedCell.y < Data[0].size() && NewSelectedCell.z < Data[0][0].size())
	{
		Data[static_cast<int>(NewSelectedCell.x)][static_cast<int>(NewSelectedCell.y)][static_cast<int>(NewSelectedCell.z)].bSelected = true;
	}

	for (size_t i = 0; i < ClientOnSelectedCellChangedCallbacks.size(); i++)
	{
		ClientOnSelectedCellChangedCallbacks[i](NewSelectedCell);
	}
}

void MeasurementGrid::AddOnSelectedCellChangedCallback(std::function<void(glm::vec3 SelectedCellIndex)> Callback)
{
	if (Callback == nullptr)
		return;

	ClientOnSelectedCellChangedCallbacks.push_back(Callback);
}