#include "VectorDispersionLayerProducer.h"
using namespace FocalEngine;

void(*VectorDispersionLayerProducer::OnCalculationsEndCallbackImpl)(DataLayer*) = nullptr;

VectorDispersionLayerProducer::VectorDispersionLayerProducer()
{
	JITTER_MANAGER.SetOnCalculationsEndCallback(OnJitterCalculationsEnd);
}

VectorDispersionLayerProducer::~VectorDispersionLayerProducer() {}

void VectorDispersionLayerProducer::WorkOnNode(GridNode* CurrentNode)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	MeshAnalysisData* CurrentMeshAnalysisData = ActiveObject->GetMeshAnalysisData();
	if (CurrentMeshAnalysisData == nullptr)
		return;

	if (CurrentNode->TrianglesInCell.empty())
		return;

	glm::dvec3 Sum(0.0), SumOfSquares(0.0);
	for (const int TriangleIndex : CurrentNode->TrianglesInCell)
	{
		for (const glm::vec3& CurrentNormal : CurrentMeshAnalysisData->TrianglesNormals[TriangleIndex])
		{
			Sum += glm::dvec3(CurrentNormal);
			SumOfSquares += glm::dvec3(CurrentNormal) * glm::dvec3(CurrentNormal);
		}
	}

	const double NormalCount = static_cast<double>(CurrentNode->TrianglesInCell.size() * 3);
	const glm::dvec3 Mean = Sum / NormalCount;

	double XPortionOfResult = SumOfSquares.x / NormalCount - Mean.x * Mean.x;
	if (isnan(XPortionOfResult))
		XPortionOfResult = 0.0;
	double YPortionOfResult = SumOfSquares.y / NormalCount - Mean.y * Mean.y;
	if (isnan(YPortionOfResult))
		YPortionOfResult = 0.0;
	double ZPortionOfResult = SumOfSquares.z / NormalCount - Mean.z * Mean.z;
	if (isnan(ZPortionOfResult))
		ZPortionOfResult = 0.0;

	double DoubleResult = sqrt(XPortionOfResult + YPortionOfResult + ZPortionOfResult);

	if (isnan(DoubleResult))
		DoubleResult = 0.0;

	CurrentNode->UserData = DoubleResult;
}

void VectorDispersionLayerProducer::CalculateWithJitterAsync(bool bSmootherResult)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr || ActiveObject->GetType() != DATA_SOURCE_TYPE::MESH)
		return;

	bWaitForJitterResult = true;
	uint64_t StartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);

	JITTER_MANAGER.CalculateWithGridJitterAsync(WorkOnNode, bSmootherResult, bCalculateStandardDeviation);
}

void VectorDispersionLayerProducer::OnJitterCalculationsEnd(DataLayer* NewLayer)
{
	if (!VECTOR_DISPERSION_LAYER_PRODUCER.bWaitForJitterResult)
		return;

	VECTOR_DISPERSION_LAYER_PRODUCER.bWaitForJitterResult = false;

	AnalysisObject* CurrentObject = NewLayer->GetMainParentObject();
	if (CurrentObject == nullptr)
		return;

	MeshAnalysisData* CurrentMeshAnalysisData = CurrentObject->GetMeshAnalysisData();
	if (CurrentMeshAnalysisData == nullptr)
		return;

	NewLayer->SetType(LAYER_TYPE::VECTOR_DISPERSION);

	CurrentObject->AddLayer(NewLayer);
	CurrentObject->SetActiveLayer(NewLayer->GetID());

	if (VECTOR_DISPERSION_LAYER_PRODUCER.bCalculateStandardDeviation)
	{
		uint64_t StartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);
		std::vector<float> TrianglesToStandardDeviation = JITTER_MANAGER.ProduceStandardDeviationData();
		DataLayer* StandardDeviationLayer = new DataLayer({ CurrentObject->GetID() }, TrianglesToStandardDeviation);
		StandardDeviationLayer->SetType(LAYER_TYPE::STANDARD_DEVIATION);
		StandardDeviationLayer->SetCaption(LAYER_MANAGER.SuitableNewLayerCaption("Standard deviation"));

		StandardDeviationLayer->DebugInfo = new DataLayerDebugInfo();
		DataLayerDebugInfo* DebugInfo = StandardDeviationLayer->DebugInfo;
		DebugInfo->Type = "VectorDispersionDeviationLayerDebugInfo";
		DebugInfo->AddEntry("Start time", StartTime);
		DebugInfo->AddEntry("End time", TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS));
		DebugInfo->AddEntry("Source layer ID", UNIQUE_ID.ToString(CurrentObject->Layers.back()->GetID()));
		DebugInfo->AddEntry("Source layer caption", CurrentObject->Layers.back()->GetCaption());

		CurrentObject->AddLayer(StandardDeviationLayer);
	}

	if (OnCalculationsEndCallbackImpl != nullptr)
		OnCalculationsEndCallbackImpl(NewLayer);
}

void VectorDispersionLayerProducer::RenderDebugInfoForSelectedNode(MeasurementGrid* Grid)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	MeshAnalysisData* CurrentMeshAnalysisData = ActiveObject->GetMeshAnalysisData();
	if (CurrentMeshAnalysisData == nullptr)
		return;

	FEEntity* ActiveEntity = ANALYSIS_OBJECT_MANAGER.GetActiveEntity();
	if (ActiveEntity == nullptr)
		return;

	if (Grid == nullptr || Grid->SelectedCell == glm::vec3(-1.0))
		return;

	Grid->UpdateLineRepresentation();
}

void VectorDispersionLayerProducer::CalculateOnWholeModel()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr || ActiveObject->GetType() != DATA_SOURCE_TYPE::MESH)
		return;

	bWaitForJitterResult = true;
	uint64_t StartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);

	JITTER_MANAGER.CalculateOnEntireObject(WorkOnNode);
}

void VectorDispersionLayerProducer::SetOnCalculationsEndCallback(void(*Func)(DataLayer*))
{
	OnCalculationsEndCallbackImpl = Func;
}

bool VectorDispersionLayerProducer::GetShouldCalculateStandardDeviation()
{
	return bCalculateStandardDeviation;
}
void VectorDispersionLayerProducer::SetShouldCalculateStandardDeviation(bool NewValue)
{
	bCalculateStandardDeviation = NewValue;
}