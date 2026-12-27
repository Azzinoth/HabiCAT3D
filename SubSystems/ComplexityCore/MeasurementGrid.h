#pragma once

#include "../AnalysisObjectManager.h"
#include "Layers/DataLayer.h"

struct ElementRange
{
	int First = 0;
	int Count = 0;
};

struct GridNode
{
    FEAABB AABB;
    std::vector<int> TrianglesInCell;
	// Neighbour points are usually in the same cell, so ranges of them are kept.
	std::vector<ElementRange> PointRangesInCell;
	int PointCount = 0;
    glm::vec3 AverageCellNormal = glm::vec3(0.0f);
    glm::vec3 CellTrianglesCentroid = glm::vec3(0.0f);
    double UserData = 0.0;

    bool bWasRenderedLastFrame = false;
    bool bSelected = false;

	void AddPoints(int First, int Count)
	{
		PointCount += Count;
		if (!PointRangesInCell.empty() && PointRangesInCell.back().First + PointRangesInCell.back().Count == First)
		{
			PointRangesInCell.back().Count += Count;
		}
		else
		{
			PointRangesInCell.push_back({ First, Count });
		}
	}
};

struct CellTriangle
{
	// Its length is twice the triangle area and its direction is the triangle normal.
	glm::dvec3 EdgesCrossProduct;
	double Area;
	float Weight;
	// Weighted rugosities of all next triangles of the cell can not have a smaller sum, for any projection plane.
	double SmallestSumOfNext;
};

// Vectors that cell functions reuse from cell to cell, each thread has its own.
struct CellFunctionMemory
{
	std::vector<CellTriangle> Triangles;
	std::vector<Point_3> FittingPoints;
	std::vector<glm::vec3> Points;
	std::vector<double> PointsMatrix;
};
inline thread_local CellFunctionMemory CELL_FUNCTION_MEMORY;

// Splits elements between light threads and waits for all of them.
void RunOnRangesInThreads(size_t ElementCount, const std::function<void(size_t FirstIndex, size_t EndIndex)>& Func);

struct MeasurementGrid
{
    std::vector<std::vector<std::vector<GridNode>>> Data;
    glm::vec3 SelectedCell = glm::vec3(-1.0);
    float TimeTakenToGenerateInMS = 0.0f;
    float TimeTakenFillCellsWithTriangleInfo = 0.0f;
    float TimeTakenToCalculate = 0.0f;
    int DebugTotalTrianglesInCells = 0;
	int DebugTotalPointsInCells = 0;
    int RenderingMode = 0;

    bool bFullyLoaded = false;
    // Fill of the grid only counts triangles or points of each cell in UserData, lists of cells stay empty.
    bool bOnlyCountElements = false;
    bool bShowTrianglesInCells = true;

    MeasurementGrid();
    ~MeasurementGrid();

    void Init(FEAABB AABB, float ResolutionInM = 0.0f);
    void FillCellsWithTriangleInfo();
	void FillCellsWithPointInfo();

    void MouseClick(double MouseX, double MouseY, glm::mat4 TransformMat = glm::identity<glm::mat4>());
	void ClearSelection();

    // Calculates values of all triangles or points in threads and gives them to Func in blocks.
    void RunOnElementValues(const std::function<void(size_t FirstIndex, const std::vector<float>& Values)>& Func);
    size_t GetElementCount();

    void RunOnAllNodes(std::function<void(GridNode* CurrentNode)> Func);

    bool IsInTriangleMode();
	void UpdateLineRepresentation();

	void AddOnSelectedCellChangedCallback(std::function<void(glm::vec3 SelectedCellIndex)> Callback);
private:
    void InitializeSegment(size_t BeginIndex, size_t EndIndex, glm::ivec3 CellCount, glm::ivec3 FirstCell, FEAABB GridAABB, float CellSize);

    bool bUsingMultiThreading = true;
	bool bTriangleMode = true;

	FEEntity* GridLinesEntity = nullptr;

    struct GridThreadData
    {
        int FirstIndexInArray;
        int LastIndexInArray;
        float* ElementValues = nullptr;
    };

    // Neighbour elements are usually in the same cell, so one task can add up to eight of them.
    struct GridUpdateTask
    {
        uint64_t FirstIndex : 10;
        uint64_t SecondIndex : 10;
        uint64_t ThirdIndex : 10;
        uint64_t FirstElementIndex : 31;
        uint64_t AdditionalElementCount : 3;

        int GetFirstElement() const { return static_cast<int>(FirstElementIndex); }
        int GetLastElement() const { return static_cast<int>(FirstElementIndex + AdditionalElementCount); }
    };
    static void AddElementToTasks(std::vector<GridUpdateTask>& Tasks, size_t FirstIndex, size_t SecondIndex, size_t ThirdIndex, int ElementIndex);

    // Cells of each triangle, triangles are in ascending order. One list per thread that filled the grid.
    std::vector<std::vector<GridUpdateTask>> TriangleTasks;

    void FillGridWithTrianglesDataThread(void* InputData, void* OutputData);
    void CalculateTriangleValues(const GridThreadData& TriangleRange);
	void FillGridWithPointsDataThread(void* InputData, void* OutputData);

	void InternalSetSelectedCell(glm::vec3 NewSelectedCell);
	std::vector<std::function<void(glm::vec3 SelectedCellIndex)>> ClientOnSelectedCellChangedCallbacks;
};