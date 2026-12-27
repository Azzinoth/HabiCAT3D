#pragma once

#include "../AnalysisObjectManager.h"
#include "Layers/DataLayer.h"

struct GridNode
{
    FEAABB AABB;
    std::vector<int> TrianglesInCell;
	std::vector<int> PointsInCell;
    glm::vec3 AverageCellNormal = glm::vec3(0.0f);
    glm::vec3 CellTrianglesCentroid = glm::vec3(0.0f);
    double UserData = 0.0;

    bool bWasRenderedLastFrame = false;
    bool bSelected = false;
};

// Splits elements between light threads and waits for all of them.
void RunOnRangesInThreads(size_t ElementCount, const std::function<void(size_t FirstIndex, size_t EndIndex)>& Func);

struct MeasurementGrid
{
    std::vector<std::vector<std::vector<GridNode>>> Data;
    glm::vec3 SelectedCell = glm::vec3(-1.0);
    float TimeTakenToGenerateInMS = 0.0f;
    float TimeTakenFillCellsWithTriangleInfo = 0.0f;
    float TimeTakenToCalculate = 0.0f;
    float TimeTakenToFillMeasurementData = 0.0f;
    std::vector<float> PerTriangleMeasurementData;
    std::vector<float> PerPointMeasurementData;
    int DebugTotalTrianglesInCells = 0;
	int DebugTotalPointsInCells = 0;
    int RenderingMode = 0;

    bool bFullyLoaded = false;
    // Fill of the grid only counts triangles or points of each cell in UserData, TrianglesInCell and PointsInCell stay empty.
    bool bOnlyCountElements = false;
    bool bShowTrianglesInCells = true;

    MeasurementGrid();
    ~MeasurementGrid();

    void Init(FEAABB AABB, float ResolutionInM = 0.0f);
    void FillCellsWithTriangleInfo();
	void FillCellsWithPointInfo();

    void MouseClick(double MouseX, double MouseY, glm::mat4 TransformMat = glm::identity<glm::mat4>());
	void ClearSelection();

    void FillMeasurementData();

    void RunOnAllNodes(std::function<void(GridNode* CurrentNode)> Func);

    bool IsInTriangleMode();
	void UpdateLineRepresentation();

	void AddOnSelectedCellChangedCallback(std::function<void(glm::vec3 SelectedCellIndex)> Callback);
private:
    void InitializeSegment(size_t BeginIndex, size_t EndIndex, glm::ivec3 CellCount, glm::ivec3 FirstCell, FEAABB GridAABB, float CellSize);

    bool bUsingMultiThreading = true;
	bool bTriangleMode = true;

	FEEntity* GridLinesEntity = nullptr;

    void FillPerTriangleMeasurementData();
    void FillPerPointMeasurementData();

    struct GridThreadData
    {
        int FirstIndexInArray;
        int LastIndexInArray;
    };

    struct GridUpdateTask
    {
        unsigned int FirstIndex : 10;
        unsigned int SecondIndex : 10;
        unsigned int ThirdIndex : 10;
        int GeometryElementIndexToAdd = -1;

        GridUpdateTask(int FirstIndex, int SecondIndex, int ThirdIndex, int GeometryElementIndexToAdd)
            : FirstIndex(FirstIndex), SecondIndex(SecondIndex), ThirdIndex(ThirdIndex), GeometryElementIndexToAdd(GeometryElementIndexToAdd) {}
    };

    // Cells of each triangle, triangles are in ascending order. One list per thread that filled the grid.
    std::vector<std::vector<GridUpdateTask>> TriangleTasks;

    void FillGridWithTrianglesDataThread(void* InputData, void* OutputData);
	void FillGridWithPointsDataThread(void* InputData, void* OutputData);

	void InternalSetSelectedCell(glm::vec3 NewSelectedCell);
	std::vector<std::function<void(glm::vec3 SelectedCellIndex)>> ClientOnSelectedCellChangedCallbacks;
};