#include "FractalDimensionLayerProducer.h"
using namespace FocalEngine;
#include "../../../UI/UIManager.h"

void(*FractalDimensionLayerProducer::OnCalculationsEndCallbackImpl)(DataLayer*) = nullptr;

FractalDimensionLayerProducer::FractalDimensionLayerProducer()
{
	JITTER_MANAGER.SetOnCalculationsEndCallback(OnJitterCalculationsEnd);
	if (!APPLICATION.HasConsoleWindow())
		DEVELOPER_MODE.AddOnDebugGridSelectedCellChangedCallback(OnDebugGridSelectedCellChanged);
}

FractalDimensionLayerProducer::~FractalDimensionLayerProducer() {}

std::pair<double, double> LinearRegression(const std::vector<double>& XValues, const std::vector<double>& YValues)
{
	double NumPoints = static_cast<double>(XValues.size());
	double SumX = 0.0, SumY = 0.0, sumXY = 0.0, SumXSquared = 0.0;

	for (size_t i = 0; i < NumPoints; i++)
	{
		SumX += XValues[i];
		SumY += YValues[i];
		sumXY += XValues[i] * YValues[i];
		SumXSquared += XValues[i] * XValues[i];
	}

	double Slope = (NumPoints * sumXY - SumX * SumY) / (NumPoints * SumXSquared - SumX * SumX);
	double Intercept = (SumY - Slope * SumX) / NumPoints;

	return std::make_pair(Slope, Intercept);
}

std::vector<double> GenerateBoxSizes(double MinSize, double MaxSize, double Factor)
{
	std::vector<double> Sizes;
	for (double Size = MaxSize; Size >= MinSize; Size /= Factor)
		Sizes.push_back(Size);
	
	return Sizes;
}

// Same check as FEAABB::ContainsPoint.
static bool IsPointInBox(const glm::vec3& Point, const glm::vec3& BoxMin, const glm::vec3& BoxMax)
{
	return (Point.x >= BoxMin.x && Point.x <= BoxMax.x) &&
		   (Point.y >= BoxMin.y && Point.y <= BoxMax.y) &&
		   (Point.z >= BoxMin.z && Point.z <= BoxMax.z);
}

void FractalDimensionLayerProducer::WorkOnNode(GridNode* CurrentNode)
{
	double FractalDimension = FRACTAL_DIMENSION_LAYER_PRODUCER.RunOnAllInternalNodesWithData(CurrentNode);

	if (isnan(FractalDimension))
		FractalDimension = 0;
	
	// I did not encounter any fractal dimension values greater than 3.0, but I am limiting it to 3.0 just in case.
	if (FractalDimension > 3.0)
		FractalDimension = 3.0;

	CurrentNode->UserData = FractalDimension;
}

void FractalDimensionLayerProducer::CalculateWithJitterAsync(bool bSmootherResult)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	bWaitForJitterResult = true;
	uint64_t StartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);

	// Before each run, we set the IgnoreValueFunction relevant to the fractal dimension calculation.
	if (bFilterFractalDimensionValues)
	{
		JITTER_MANAGER.SetIgnoreValueFunction([](float Value) -> bool {
			return Value < 2.0f;
		});
	}
	else
	{
		JITTER_MANAGER.SetIgnoreValueFunction([](float Value) -> bool {
			return false;
		});
	}
		
	JITTER_MANAGER.SetFallbackValue(ActiveObject->GetType() == DATA_SOURCE_TYPE::MESH ? 2.0f : 0.0f);
	JITTER_MANAGER.CalculateWithGridJitterAsync(WorkOnNode, bSmootherResult, bCalculateStandardDeviation && ActiveObject->GetType() == DATA_SOURCE_TYPE::MESH);
}

void FractalDimensionLayerProducer::OnJitterCalculationsEnd(DataLayer* NewLayer)
{
	AnalysisObject* CurrentObject = NewLayer->GetMainParentObject();
	if (CurrentObject == nullptr)
		return;

	if (!FRACTAL_DIMENSION_LAYER_PRODUCER.bWaitForJitterResult)
		return;

	NewLayer->SetType(LAYER_TYPE::FRACTAL_DIMENSION);
	NewLayer->SetCaption(LAYER_MANAGER.SuitableNewLayerCaption("Fractal Dimension"));

	FRACTAL_DIMENSION_LAYER_PRODUCER.bWaitForJitterResult = false;

	NewLayer->DebugInfo->AddEntry("FD outliers: ", std::string(FRACTAL_DIMENSION_LAYER_PRODUCER.bFilterFractalDimensionValues ? "Yes" : "No"));

	CurrentObject->AddLayer(NewLayer);
	CurrentObject->SetActiveLayer(NewLayer->GetID());

	if (FRACTAL_DIMENSION_LAYER_PRODUCER.bCalculateStandardDeviation && CurrentObject->GetType() == DATA_SOURCE_TYPE::MESH)
	{
		uint64_t StartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);
		std::vector<float> TrianglesToStandardDeviation = JITTER_MANAGER.ProduceStandardDeviationData();
		DataLayer* StandardDeviationLayer = new DataLayer({ CurrentObject->GetID() }, TrianglesToStandardDeviation);
		StandardDeviationLayer->SetType(LAYER_TYPE::STANDARD_DEVIATION);
		StandardDeviationLayer->SetCaption(LAYER_MANAGER.SuitableNewLayerCaption("Standard deviation"));
		
		StandardDeviationLayer->DebugInfo = new DataLayerDebugInfo();
		DataLayerDebugInfo* DebugInfo = StandardDeviationLayer->DebugInfo;
		DebugInfo->Type = "FractalDimensionDeviationLayerDebugInfo";
		DebugInfo->AddEntry("Start time", StartTime);
		DebugInfo->AddEntry("End time", TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS));
		DebugInfo->AddEntry("Source layer ID", UNIQUE_ID.ToString(CurrentObject->Layers.back()->GetID()));
		DebugInfo->AddEntry("Source layer caption", CurrentObject->Layers.back()->GetCaption());

		CurrentObject->AddLayer(StandardDeviationLayer);
	}

	if (OnCalculationsEndCallbackImpl != nullptr)
		OnCalculationsEndCallbackImpl(NewLayer);
}

void FractalDimensionLayerProducer::RenderDebugInfoForSelectedNode(MeasurementGrid* Grid)
{
	if (Grid == nullptr || Grid->SelectedCell == glm::vec3(-1.0))
		return;

	RenderDebugInfoWindow(Grid);
}

void FractalDimensionLayerProducer::RenderDebugInfoWindow(MeasurementGrid* Grid)
{
	if (ImGui::GetCurrentContext()->WithinFrameScope)
	{
		if (ImGui::Begin("Fractal dimension debug settings"))
		{
			std::vector<std::string> BoxSizeStrings = { "0", "1", "2", "3" };

			if (ImGui::BeginCombo("Box sizes depth", BoxSizeStrings[DebugBoxSizeIndex].c_str()))
			{
				for (int BoxSizeIndex = 0; BoxSizeIndex < 4; BoxSizeIndex++)
				{
					bool bIsSelected = (DebugBoxSizeIndex == BoxSizeIndex);
					if (ImGui::Selectable(BoxSizeStrings[BoxSizeIndex].c_str(), bIsSelected))
					{
						DebugBoxSizeIndex = BoxSizeIndex;
						FRACTAL_DIMENSION_LAYER_PRODUCER.UpdateDebugBoxes(Grid->SelectedCell);
					}

					if (bIsSelected)
						ImGui::SetItemDefaultFocus();
				}
				ImGui::EndCombo();
			}

			ImGui::Text("Number of boxes: %d", DebugBoxCount);
			ImGui::Text("Fractal value: %.2f", DebugFractalDimension);

			for (size_t i = 0; i < DebugLogInverseSizes.size(); i++)
			{
				ImGui::Text(("Log inverse size " + std::to_string(i) + ": %.2f").c_str(), DebugLogInverseSizes[i]);
			}

			for (size_t i = 0; i < DebugLogInverseSizes.size(); i++)
			{
				ImGui::Text(("Log count " + std::to_string(i) + ": %.2f").c_str(), DebugLogCounts[i]);
			}

			for (size_t i = 0; i < DebugLogInverseSizes.size(); i++)
			{
				ImGui::Text(("Count " + std::to_string(i) + ": %d").c_str(), DebugCounts[i]);
			}

			ImGui::Text("That is how fractal value will be calculated: \n");
			ImGui::Text("std::pair<double, double> coefficients = linearRegression(logInverseSizes, logCounts);\n");
			ImGui::Text("double FractalDimension = coefficients.first;");

			ImGui::End();
		}
	}
}

void FractalDimensionLayerProducer::CalculateOnEntireObject()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	bWaitForJitterResult = true;
	uint64_t StartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);

	// Before each run, we set the IgnoreValueFunction relevant to the fractal dimension calculation.
	if (bFilterFractalDimensionValues)
	{
		JITTER_MANAGER.SetIgnoreValueFunction([](float Value) -> bool {
			return Value < 2.0f;
		});
	}
	else
	{
		JITTER_MANAGER.SetIgnoreValueFunction([](float Value) -> bool {
			return false;
		});
	}

	JITTER_MANAGER.SetFallbackValue(ActiveObject->GetType() == DATA_SOURCE_TYPE::MESH ? 2.0f : 0.0f);
	JITTER_MANAGER.CalculateOnEntireObject(WorkOnNode);
}

void FractalDimensionLayerProducer::SetOnCalculationsEndCallback(void(*Func)(DataLayer*))
{
	OnCalculationsEndCallbackImpl = Func;
}

bool FractalDimensionLayerProducer::GetShouldFilterFractalDimensionValues()
{
	return bFilterFractalDimensionValues;
}

void FractalDimensionLayerProducer::SetShouldFilterFractalDimensionValues(bool NewValue)
{
	bFilterFractalDimensionValues = NewValue;
}

bool FractalDimensionLayerProducer::GetShouldCalculateStandardDeviation()
{
	return bCalculateStandardDeviation;
}

void FractalDimensionLayerProducer::SetShouldCalculateStandardDeviation(bool NewValue)
{
	bCalculateStandardDeviation = NewValue;
}

double FractalDimensionLayerProducer::RunOnAllInternalNodesWithData(GridNode* OuterNode, std::function<void(int BoxSizeIndex, FEAABB BoxAABB)> FunctionWithAdditionalCode)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return 0.0;

	DATA_SOURCE_TYPE CurrentType = ActiveObject->GetType();

	ResourceAnalysisData* CurrentAnalysisData = ActiveObject->GetAnalysisData();
	if (CurrentAnalysisData == nullptr)
		return 0.0;

	MeshAnalysisData* CurrentMeshAnalysisData = ActiveObject->GetMeshAnalysisData();
	if (CurrentType == DATA_SOURCE_TYPE::MESH && CurrentMeshAnalysisData == nullptr)
		return 0.0;
	PointCloudAnalysisData* CurrentPointCloudAnalysisData = ActiveObject->GetPointCloudAnalysisData();
	if (CurrentType == DATA_SOURCE_TYPE::POINT_CLOUD && CurrentPointCloudAnalysisData == nullptr)
		return 0.0;

	if (CurrentType == DATA_SOURCE_TYPE::MESH && OuterNode->TrianglesInCell.empty() ||
		CurrentType == DATA_SOURCE_TYPE::POINT_CLOUD && OuterNode->PointsInCell.empty())
		return 0.0;

	// Generate a sequence of box sizes
	double VoxelSize = OuterNode->AABB.GetMax()[0] - OuterNode->AABB.GetMin()[0];

	std::vector<double> DivisionFactors = { 32.0, 16.0, 8.0, 4.0 };
	std::vector<double> BoxSizes;
	for (size_t i = 0; i < DivisionFactors.size(); i++)
		BoxSizes.push_back(VoxelSize / DivisionFactors[i]);

	std::vector<double> LogInverseSizes;
	std::vector<double> LogCounts;
	std::vector<int> Counts;

	// Each box is made of eight boxes of the previous size, so one pass over points is enough to count boxes of all sizes.
	int PointBoxCounts[4] = { 0, 0, 0, 0 };
	if (CurrentType == DATA_SOURCE_TYPE::POINT_CLOUD)
	{
		const int FirstBoxOfSize[4] = { 0, 32768, 36864, 37376 };
		char OccupiedBoxes[37440] = {};
		const glm::dvec3 NodeMin = glm::dvec3(OuterNode->AABB.GetMin());
		for (const int PointIndex : OuterNode->PointsInCell)
		{
			const FEPointCloudVertex& CurrentPoint = CurrentPointCloudAnalysisData->RawPointCloudData[PointIndex];

			// A point can occupy only one box; points exactly on the max face of the node AABB belong to the last box.
			int X = std::clamp(static_cast<int>((CurrentPoint.X - NodeMin.x) / BoxSizes[0]), 0, 31);
			int Y = std::clamp(static_cast<int>((CurrentPoint.Y - NodeMin.y) / BoxSizes[0]), 0, 31);
			int Z = std::clamp(static_cast<int>((CurrentPoint.Z - NodeMin.z) / BoxSizes[0]), 0, 31);

			for (int i = 0; i < 4; i++, X /= 2, Y /= 2, Z /= 2)
			{
				const int Divisions = 32 >> i;
				char& bOccupied = OccupiedBoxes[FirstBoxOfSize[i] + (X * Divisions + Y) * Divisions + Z];
				if (bOccupied)
					break;

				bOccupied = true;
				PointBoxCounts[i]++;

				if (FunctionWithAdditionalCode != nullptr)
				{
					const double BoxSize = BoxSizes[i];
					glm::vec3 BoxMin(X * BoxSize + NodeMin.x, Y * BoxSize + NodeMin.y, Z * BoxSize + NodeMin.z);
					glm::vec3 BoxMax((X + 1) * BoxSize + NodeMin.x, (Y + 1) * BoxSize + NodeMin.y, (Z + 1) * BoxSize + NodeMin.z);
					FunctionWithAdditionalCode(i, FEAABB(BoxMin, BoxMax));
				}
			}
		}
	}

	std::vector<std::pair<glm::ivec3, glm::ivec3>> TrianglesBoxRanges(OuterNode->TrianglesInCell.size());
	for (size_t i = 0; i < BoxSizes.size(); i++)
	{
		double BoxSize = BoxSizes[i];

		// Create a 3D grid that covers the entire bounding box
		int GridX = static_cast<int>(DivisionFactors[i]);
		int GridY = static_cast<int>(DivisionFactors[i]);
		int GridZ = static_cast<int>(DivisionFactors[i]);

		int Count = PointBoxCounts[i];
		std::vector<char> Grid(CurrentType == DATA_SOURCE_TYPE::MESH ? GridX * GridY * GridZ : 0, false);

		size_t ElementCount = CurrentType == DATA_SOURCE_TYPE::MESH ? OuterNode->TrianglesInCell.size() : 0;
		// Iterate through all triangles.
		for (size_t j = 0; j < ElementCount; j++)
		{
			const std::array<glm::dvec3, 3> CurrentTriangle = CurrentMeshAnalysisData->Triangles[OuterNode->TrianglesInCell[j]];

			if (i == 0)
			{
				FEAABB TriangleBBox = FEAABB(CurrentTriangle);
				const glm::vec3 TriangleMin = TriangleBBox.GetMin() - OuterNode->AABB.GetMin();
				const glm::vec3 TriangleMax = TriangleBBox.GetMax() - OuterNode->AABB.GetMin();
				TrianglesBoxRanges[j] = { glm::ivec3(glm::dvec3(TriangleMin) / BoxSize), glm::ivec3(glm::dvec3(TriangleMax) / BoxSize) };
			}

			// Each box is made of eight boxes of the previous size.
			int MinGridX = TrianglesBoxRanges[j].first.x / (1 << i);
			int MinGridY = TrianglesBoxRanges[j].first.y / (1 << i);
			int MinGridZ = TrianglesBoxRanges[j].first.z / (1 << i);
			int MaxGridX = TrianglesBoxRanges[j].second.x / (1 << i);
			int MaxGridY = TrianglesBoxRanges[j].second.y / (1 << i);
			int MaxGridZ = TrianglesBoxRanges[j].second.z / (1 << i);

			// Boxes outside of the node are not counted.
			MinGridX = std::max(MinGridX, 0);
			MinGridY = std::max(MinGridY, 0);
			MinGridZ = std::max(MinGridZ, 0);
			MaxGridX = std::min(MaxGridX, GridX - 1);
			MaxGridY = std::min(MaxGridY, GridY - 1);
			MaxGridZ = std::min(MaxGridZ, GridZ - 1);

			// Most of triangles touch only boxes that are already counted.
			bool bAllBoxesAreCounted = true;
			for (int X = MinGridX; X <= MaxGridX && bAllBoxesAreCounted; ++X)
			{
				for (int Y = MinGridY; Y <= MaxGridY && bAllBoxesAreCounted; ++Y)
				{
					for (int Z = MinGridZ; Z <= MaxGridZ && bAllBoxesAreCounted; ++Z)
						bAllBoxesAreCounted = Grid[(X * GridY + Y) * GridZ + Z];
				}
			}

			if (bAllBoxesAreCounted)
				continue;

			// Box that is away from the plane of triangle can not intersect it, so full test is skipped for such box.
			// Very thin triangles have unreliable normal and are always tested in full.
			const glm::dvec3 FirstEdge = CurrentTriangle[1] - CurrentTriangle[0];
			const glm::dvec3 SecondEdge = CurrentTriangle[2] - CurrentTriangle[0];
			const glm::dvec3 TriangleNormal = glm::cross(FirstEdge, SecondEdge);
			const bool bCanSkipBoxesAwayFromPlane = glm::dot(TriangleNormal, TriangleNormal) > 1e-8 * glm::dot(FirstEdge, FirstEdge) * glm::dot(SecondEdge, SecondEdge);
			const glm::vec3 VerticesInFloat[3] = { glm::vec3(CurrentTriangle[0]), glm::vec3(CurrentTriangle[1]), glm::vec3(CurrentTriangle[2]) };

			// Box is also skipped when it is outside of triangle outline, looking along the axis that is closest to triangle normal.
			// For each edge: direction across the edge in that view, and range that triangle takes along this direction, from first vertex.
			const glm::dvec3 AbsoluteNormal = glm::abs(TriangleNormal);
			const int ViewAxis = AbsoluteNormal.x >= AbsoluteNormal.y && AbsoluteNormal.x >= AbsoluteNormal.z ? 0 : (AbsoluteNormal.y >= AbsoluteNormal.z ? 1 : 2);
			const int FirstViewAxis = (ViewAxis + 1) % 3;
			const int SecondViewAxis = (ViewAxis + 2) % 3;
			glm::dvec2 AcrossEdge[3];
			double TriangleMinAcrossEdge[3];
			double TriangleMaxAcrossEdge[3];
			for (int Edge = 0; Edge < 3; Edge++)
			{
				const glm::dvec3 EdgeVector = CurrentTriangle[(Edge + 1) % 3] - CurrentTriangle[Edge];
				AcrossEdge[Edge] = glm::dvec2(-EdgeVector[SecondViewAxis], EdgeVector[FirstViewAxis]);

				TriangleMinAcrossEdge[Edge] = 0.0;
				TriangleMaxAcrossEdge[Edge] = 0.0;
				for (int Vertex = 1; Vertex < 3; Vertex++)
				{
					const glm::dvec3 FromFirstVertex = CurrentTriangle[Vertex] - CurrentTriangle[0];
					const double VertexPosition = AcrossEdge[Edge].x * FromFirstVertex[FirstViewAxis] + AcrossEdge[Edge].y * FromFirstVertex[SecondViewAxis];
					TriangleMinAcrossEdge[Edge] = std::min(TriangleMinAcrossEdge[Edge], VertexPosition);
					TriangleMaxAcrossEdge[Edge] = std::max(TriangleMaxAcrossEdge[Edge], VertexPosition);
				}
			}

			for (int X = MinGridX; X <= MaxGridX; ++X)
			{
				for (int Y = MinGridY; Y <= MaxGridY; ++Y)
				{
					for (int Z = MinGridZ; Z <= MaxGridZ; ++Z)
					{
						const int BoxIndex = (X * GridY + Y) * GridZ + Z;
						if (!Grid[BoxIndex])
						{
							glm::vec3 BoxMin(X * BoxSize + OuterNode->AABB.GetMin()[0], Y * BoxSize + OuterNode->AABB.GetMin()[1], Z * BoxSize + OuterNode->AABB.GetMin()[2]);
							glm::vec3 BoxMax((X + 1) * BoxSize + OuterNode->AABB.GetMin()[0], (Y + 1) * BoxSize + OuterNode->AABB.GetMin()[1], (Z + 1) * BoxSize + OuterNode->AABB.GetMin()[2]);
							if (bCanSkipBoxesAwayFromPlane)
							{
								const glm::dvec3 BoxCenter = (glm::dvec3(BoxMin) + glm::dvec3(BoxMax)) * 0.5;
								const glm::dvec3 BoxHalfSize = (glm::dvec3(BoxMax) - glm::dvec3(BoxMin)) * 0.5;
								const glm::dvec3 FromFirstVertex = BoxCenter - CurrentTriangle[0];
								const double CenterDistanceToPlane = std::abs(glm::dot(TriangleNormal, FromFirstVertex));
								const double BoxExtentAlongNormal = glm::dot(glm::abs(TriangleNormal), BoxHalfSize);
								bool bBoxIsAwayFromTriangle = CenterDistanceToPlane > BoxExtentAlongNormal * 1.001;
								for (int Edge = 0; Edge < 3 && !bBoxIsAwayFromTriangle; Edge++)
								{
									const double BoxPosition = AcrossEdge[Edge].x * FromFirstVertex[FirstViewAxis] + AcrossEdge[Edge].y * FromFirstVertex[SecondViewAxis];
									const double BoxExtent = (std::abs(AcrossEdge[Edge].x) * BoxHalfSize[FirstViewAxis] + std::abs(AcrossEdge[Edge].y) * BoxHalfSize[SecondViewAxis]) * 1.001;
									bBoxIsAwayFromTriangle = BoxPosition - BoxExtent > TriangleMaxAcrossEdge[Edge] || BoxPosition + BoxExtent < TriangleMinAcrossEdge[Edge];
								}

								// Box with a vertex inside is not skipped, full test checks vertices in float precision, the same way as here.
								if (bBoxIsAwayFromTriangle &&
									!IsPointInBox(VerticesInFloat[0], BoxMin, BoxMax) && !IsPointInBox(VerticesInFloat[1], BoxMin, BoxMax) && !IsPointInBox(VerticesInFloat[2], BoxMin, BoxMax))
									continue;
							}

							FEAABB Box(BoxMin, BoxMax);

							if (GEOMETRY.IsAABBIntersectTriangle(Box, CurrentTriangle))
							{
								Grid[BoxIndex] = true;
								Count++;

								if (FunctionWithAdditionalCode != nullptr)
								{
									// If the user has provided a function to run on each box, we run it here.
									// This is useful for debugging purposes.
									FunctionWithAdditionalCode(static_cast<int>(i), Box);
								}
							}
						}
					}
				}
			}
		}

		// Store the logarithm values for linear regression.
		LogInverseSizes.push_back(std::log10(1.0 / BoxSize));
		Counts.push_back(Count);
		LogCounts.push_back(std::log10(static_cast<double>(Count)));
	}

	// Perform linear regression to estimate the fractal dimension.
	std::pair<double, double> Coefficients = LinearRegression(LogInverseSizes, LogCounts);
	double FractalDimension = Coefficients.first;

	return FractalDimension;
}

void FractalDimensionLayerProducer::UpdateDebugBoxes(glm::vec3 SelectedCell)
{
	MeasurementGrid* DebugGrid = DEVELOPER_MODE.GetDebugGrid();
	if (DebugGrid == nullptr)
	{
		MAIN_SCENE_MANAGER.ClearLinesFromEntity(FRACTAL_DIMENSION_LAYER_PRODUCER.DebugLinesEntity);
		return;
	}

	if (SelectedCell == glm::vec3(-1.0))
	{
		MAIN_SCENE_MANAGER.ClearLinesFromEntity(FRACTAL_DIMENSION_LAYER_PRODUCER.DebugLinesEntity);
		return;
	}

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
	{
		MAIN_SCENE_MANAGER.ClearLinesFromEntity(FRACTAL_DIMENSION_LAYER_PRODUCER.DebugLinesEntity);
		return;
	}

	FEEntity* ActiveEntity = ActiveObject->GetEntity();
	if (ActiveEntity == nullptr)
	{
		MAIN_SCENE_MANAGER.ClearLinesFromEntity(FRACTAL_DIMENSION_LAYER_PRODUCER.DebugLinesEntity);
		return;
	}

	DataLayer* ActiveLayer = ActiveObject->GetActiveLayer();
	if (ActiveLayer == nullptr || ActiveLayer->GetType() != LAYER_TYPE::FRACTAL_DIMENSION)
	{
		MAIN_SCENE_MANAGER.ClearLinesFromEntity(FRACTAL_DIMENSION_LAYER_PRODUCER.DebugLinesEntity);
		return;
	}

	GridNode* CurrentNode = &DebugGrid->Data[int(DebugGrid->SelectedCell.x)][int(DebugGrid->SelectedCell.y)][int(DebugGrid->SelectedCell.z)];

	std::vector<FELine> LinesToRender;
	double FractalDimension = FRACTAL_DIMENSION_LAYER_PRODUCER.RunOnAllInternalNodesWithData(CurrentNode, [&](int BoxSizeIndex, FEAABB BoxAABB) {
		if (BoxSizeIndex == FRACTAL_DIMENSION_LAYER_PRODUCER.DebugBoxSizeIndex)
		{
			std::vector<FELine> AABBLines = GEOMETRY.GetAABBEdges(BoxAABB);
			for (size_t i = 0; i < AABBLines.size(); i++)
			{
				AABBLines[i].Color = glm::vec3(1.0, 0.0, 0.0);
				AABBLines[i].Width = 0.2f;
				LinesToRender.push_back(AABBLines[i]);
			}
			FRACTAL_DIMENSION_LAYER_PRODUCER.DebugBoxCount++;
		}
	});

	MAIN_SCENE_MANAGER.AddLinesToEntity(&FRACTAL_DIMENSION_LAYER_PRODUCER.DebugLinesEntity, LinesToRender);
	if (FRACTAL_DIMENSION_LAYER_PRODUCER.DebugLinesEntity != nullptr && FRACTAL_DIMENSION_LAYER_PRODUCER.DebugLinesEntity->GetParentEntity() != ActiveEntity)
		ActiveEntity->AttachChild(FRACTAL_DIMENSION_LAYER_PRODUCER.DebugLinesEntity, false);

	if (isnan(FractalDimension))
		FractalDimension = 0;

	FRACTAL_DIMENSION_LAYER_PRODUCER.DebugFractalDimension = FractalDimension;
}

void FractalDimensionLayerProducer::OnDebugGridSelectedCellChanged(glm::vec3 NewSelectedCell)
{
	FRACTAL_DIMENSION_LAYER_PRODUCER.UpdateDebugBoxes(NewSelectedCell);
}