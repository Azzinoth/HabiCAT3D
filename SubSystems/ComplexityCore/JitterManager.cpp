#include "JitterManager.h"
#include <timeapi.h>
using namespace FocalEngine;

JitterManager::JitterManager()
{
	ANALYSIS_OBJECT_MANAGER.AddOnObjectLoadCallback(JitterManager::OnNewAnalysisObjectLoaded);
	ANALYSIS_OBJECT_MANAGER.AddOnObjectDeleteCallback(JitterManager::OnAnalysisObjectDeleted);

	JitterVectorSetNames.push_back("1");
	JitterVectorSetNames.push_back("7");
	JitterVectorSetNames.push_back("13");
	JitterVectorSetNames.push_back("25");
	JitterVectorSetNames.push_back("37");
	JitterVectorSetNames.push_back("55");
	JitterVectorSetNames.push_back("73");
}

JitterManager::~JitterManager() {}

void JitterManager::OnNewAnalysisObjectLoaded(AnalysisObject* NewObject)
{
	if (NewObject == nullptr)
		return;

	ResourceAnalysisData* AnalysisData = NewObject->GetAnalysisData();
	if (AnalysisData == nullptr)
		return;

	glm::mat4 TransformMatrix = glm::identity<glm::mat4>();
	TransformMatrix = glm::scale(TransformMatrix, glm::vec3(DEFAULT_GRID_SIZE + GRID_VARIANCE / 100.0f));
	FEAABB AABBToUse = AnalysisData->GetAABB();

	FEAABB FinalAABB = AABBToUse.Transform(TransformMatrix);
	const float MaxAABBSize = FinalAABB.GetLongestAxisLength();

	PerAnalysisObjectJitterData NewPerObjectData;
	NewPerObjectData.LowestPossibleResolution = MaxAABBSize / 120;
	NewPerObjectData.HighestPossibleResolution = MaxAABBSize / 9;
	NewPerObjectData.ResolutionInM = NewPerObjectData.LowestPossibleResolution;
	JITTER_MANAGER.PerObjectData[NewObject->GetID()] = NewPerObjectData;

	delete JITTER_MANAGER.LastUsedGrid;
	JITTER_MANAGER.LastUsedGrid = nullptr;
}

void JitterManager::OnAnalysisObjectDeleted(AnalysisObject* DeletedObject)
{
	if (DeletedObject == nullptr)
		return;

	if (JITTER_MANAGER.PerObjectData.find(DeletedObject->GetID()) != JITTER_MANAGER.PerObjectData.end())
		JITTER_MANAGER.PerObjectData.erase(DeletedObject->GetID());
}

float JitterManager::GetResolutionInM()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return 0.0f;

	if (PerObjectData.find(ActiveObject->GetID()) == PerObjectData.end())
		return 0.0f;

	return PerObjectData[ActiveObject->GetID()].ResolutionInM;
}

void JitterManager::SetResolutionInM(float NewResolutionInM)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	if (PerObjectData.find(ActiveObject->GetID()) == PerObjectData.end())
		return;

	PerAnalysisObjectJitterData& Data = PerObjectData[ActiveObject->GetID()];

	if (NewResolutionInM < Data.LowestPossibleResolution)
		NewResolutionInM = Data.LowestPossibleResolution;
	if (NewResolutionInM > Data.HighestPossibleResolution)
		NewResolutionInM = Data.HighestPossibleResolution;

	Data.ResolutionInM = NewResolutionInM;
}

float JitterManager::GetLowestPossibleResolution()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return 0.0f;

	if (PerObjectData.find(ActiveObject->GetID()) == PerObjectData.end())
		return 0.0f;

	return PerObjectData[ActiveObject->GetID()].LowestPossibleResolution;
}

float JitterManager::GetHighestPossibleResolution()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return 0.0f;

	if (PerObjectData.find(ActiveObject->GetID()) == PerObjectData.end())
		return 0.0f;

	return PerObjectData[ActiveObject->GetID()].HighestPossibleResolution;
}

int JitterManager::GetJitterDoneCount()
{
	return JitterDoneCount;
}

int JitterManager::GetJitterToDoCount()
{
	return JitterToDoCount;
}

void JitterManager::CalculationThread()
{
	try
	{
		while (true)
		{
			const size_t NodeIndex = JITTER_MANAGER.NextNodeToCalculateIndex.fetch_add(1);
			if (NodeIndex >= JITTER_MANAGER.NodesToCalculate.size())
				break;

			JITTER_MANAGER.CurrentFunc(JITTER_MANAGER.NodesToCalculate[NodeIndex]);
		}
	}
	catch (const std::exception& Exception)
	{
		LOG.Add(std::string("Exception in calculation of a cell: ") + Exception.what(), "JITTER_MANAGER", FE_LOG_ERROR);
	}
	catch (...)
	{
		LOG.Add("Unknown exception in calculation of a cell.", "JITTER_MANAGER", FE_LOG_ERROR);
	}

	CELL_FUNCTION_MEMORY = CellFunctionMemory();
	JITTER_MANAGER.RunningCalculationThreadCount--;
}

bool JitterManager::Update()
{
	if (!bCellsAreInCalculation || RunningCalculationThreadCount > 0)
		return false;

	for (size_t i = 0; i < CalculationThreadIDs.size(); i++)
		THREAD_POOL.RemoveLightThread(CalculationThreadIDs[i]);
	CalculationThreadIDs.clear();

	bCellsAreInCalculation = false;
	AfterAllCurrentJitterThreadsFinished();
	return true;
}

uint64_t JitterManager::GetTimeToFinishInMS()
{
	const uint64_t CurrentTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);
	const uint64_t TimePassed = CurrentTime - StartTime;
	uint64_t ExpectedTotalTime = 0;

	if (JitterDoneCount > 0 && JitterDoneCount < JitterToDoCount)
	{
		// Remaining jitters are expected to take as long as finished ones did on average.
		ExpectedTotalTime = (LastFinishedJitterTime - StartTime) / JitterDoneCount * JitterToDoCount;
	}
	else if (JitterDoneCount == 0)
	{
		// During the first jitter only the part of its nodes that is already handed out to threads is known.
		const float FirstJitterProgress = GetProgress() * static_cast<float>(JitterToDoCount);
		if (FirstJitterProgress <= 0.0f)
			return 0;

		const float ExpectedJitterTime = static_cast<float>(NodesCalculationStartTime - StartTime) + static_cast<float>(CurrentTime - NodesCalculationStartTime) / FirstJitterProgress;
		ExpectedTotalTime = static_cast<uint64_t>(ExpectedJitterTime * static_cast<float>(JitterToDoCount));
	}

	return ExpectedTotalTime > TimePassed ? (ExpectedTotalTime - TimePassed) / 1000000 : 0;
}

int JitterManager::GetTimeToFinishInSeconds()
{
	return static_cast<int>(GetTimeToFinishInMS() / 1000);
}

void JitterManager::AfterAllCurrentJitterThreadsFinished()
{
	JITTER_MANAGER.JitterDoneCount++;
	JITTER_MANAGER.LastFinishedJitterTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);
	JITTER_MANAGER.LastUsedGrid->bFullyLoaded = true;
	JITTER_MANAGER.MoveResultDataFromGrid(JITTER_MANAGER.LastUsedGrid);

	if (JITTER_MANAGER.JitterDoneCount < JITTER_MANAGER.JitterToDoCount)
	{
		delete JITTER_MANAGER.LastUsedGrid;
		JITTER_MANAGER.LastUsedGrid = nullptr;

		CurrentJitterIndex++;
		JITTER_MANAGER.RunNextJitter();
	}
	else
	{
		delete JITTER_MANAGER.LastUsedGrid;
		JITTER_MANAGER.LastUsedGrid = nullptr;
		JITTER_MANAGER.NodesToCalculate.clear();

		OnCalculationsEnd();
	}
}

void JitterManager::CalculateWithGridJitterAsync(std::function<void(GridNode* CurrentNode)> Func, bool bSmootherResult, bool bKeepPerJitterResult, bool bOnlyCountElements)
{
	if (Func == nullptr)
		return;

	OnCalculationsStart();
	CurrentFunc = Func;
	bShouldKeepPerJitterResult = bKeepPerJitterResult;
	this->bOnlyCountElements = bOnlyCountElements;

	if (TetrahedronJitterOrientationsOptions.find(CurrentJitterVectorSetName) == TetrahedronJitterOrientationsOptions.end())
		CurrentJitterVectorSetName = "55";

	std::vector<float> TempShifts = TetrahedronJitterOrientationsOptions[CurrentJitterVectorSetName];
	if (bSmootherResult)
		TempShifts = PseudoRandom64;

	JitterToDoCount = static_cast<int>(TempShifts.size() / 4);
	if (DebugJitterToDoCount != -1)
		JitterToDoCount = DebugJitterToDoCount;

	for (size_t i = 0; i < JitterToDoCount; i++)
	{
		TempShifts[i * 4] *= 1.3f;
		TempShifts[i * 4 + 1] *= 1.3f;
		TempShifts[i * 4 + 2] *= 1.3f;
		TempShifts[i * 4 + 3] *= 1.2f;
	}

	LastUsedJitterSettings.clear();
	LastUsedJitterSettings.resize(JitterToDoCount);

	if (!bUsingAlternativeMultiThreading)
	{
		for (size_t i = 0; i < JitterToDoCount; i++)
		{
			ShiftX = TempShifts[i * 4];
			ShiftY = TempShifts[i * 4 + 1];
			ShiftZ = TempShifts[i * 4 + 2];
			GridScale = TempShifts[i * 4 + 3];

			// For debug purposes.
			LastUsedJitterSettings[i].ShiftX = ShiftX;
			LastUsedJitterSettings[i].ShiftY = ShiftY;
			LastUsedJitterSettings[i].ShiftZ = ShiftZ;
			LastUsedJitterSettings[i].GridScale = GridScale;

			RunCreationOfGridAsync();
		}
	}
	else
	{
		JITTER_MANAGER.CurrentFunc = Func;
		CurrentlyUsedShifts = TempShifts;
		CurrentJitterIndex = 0;
		RunNextJitter();
	}
}

float JitterManager::GetProgress()
{
	float Result = 0.0f;
	if (!bUsingAlternativeMultiThreading)
	{
		Result = float(JITTER_MANAGER.GetJitterDoneCount()) / float(JITTER_MANAGER.GetJitterToDoCount());
	}
	else
	{
		// Part of the current jitter that is already handed out to threads.
		float CurrentJitterProgress = 0.0f;
		if (!NodesToCalculate.empty())
			CurrentJitterProgress = std::min(1.0f, static_cast<float>(NextNodeToCalculateIndex.load()) / static_cast<float>(NodesToCalculate.size()));

		Result = (static_cast<float>(JitterDoneCount) + CurrentJitterProgress) / static_cast<float>(JitterToDoCount);
	}

	if (Result > 1.0f)
		Result = 1.0f;

	return Result;
}

void JitterManager::RunNextJitter()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	ShiftX = CurrentlyUsedShifts[CurrentJitterIndex * 4];
	ShiftY = CurrentlyUsedShifts[CurrentJitterIndex * 4 + 1];
	ShiftZ = CurrentlyUsedShifts[CurrentJitterIndex * 4 + 2];
	GridScale = CurrentlyUsedShifts[CurrentJitterIndex * 4 + 3];

	// For debug purposes.
	LastUsedJitterSettings[CurrentJitterIndex].ShiftX = ShiftX;
	LastUsedJitterSettings[CurrentJitterIndex].ShiftY = ShiftY;
	LastUsedJitterSettings[CurrentJitterIndex].ShiftZ = ShiftZ;
	LastUsedJitterSettings[CurrentJitterIndex].GridScale = GridScale;

	MeasurementGrid* Grid = new MeasurementGrid();
	JITTER_MANAGER.LastUsedGrid = Grid;
	Grid->bOnlyCountElements = bOnlyCountElements;

	FEAABB FinalAABB = JITTER_MANAGER.GetAABBForJitteredGrid(&LastUsedJitterSettings[CurrentJitterIndex], JITTER_MANAGER.GetResolutionInM());
	Grid->Init(FinalAABB, JITTER_MANAGER.GetResolutionInM());
	ActiveObject->GetType() == DATA_SOURCE_TYPE::MESH ? Grid->FillCellsWithTriangleInfo() : Grid->FillCellsWithPointInfo();

	NodesToCalculate.clear();
	for (size_t i = 0; i < Grid->Data.size() && !bOnlyCountElements; i++)
	{
		for (size_t j = 0; j < Grid->Data[i].size(); j++)
		{
			for (size_t k = 0; k < Grid->Data[i][j].size(); k++)
			{
				if (!(ActiveObject->GetType() == DATA_SOURCE_TYPE::MESH ? Grid->Data[i][j][k].TrianglesInCell.empty() : Grid->Data[i][j][k].PointCount == 0))
					NodesToCalculate.push_back(&Grid->Data[i][j][k]);
			}
		}
	}

	NextNodeToCalculateIndex = 0;
	NodesCalculationStartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);
	RunningCalculationThreadCount = static_cast<int>(std::min<size_t>(THREAD_POOL.GetThreadCount(), NodesToCalculate.size()));
	bCellsAreInCalculation = true;
	CalculationThreadIDs.resize(RunningCalculationThreadCount);
	for (size_t i = 0; i < CalculationThreadIDs.size(); i++)
	{
		CalculationThreadIDs[i] = THREAD_POOL.CreateLightThread();
		THREAD_POOL.ExecuteLightThread(CalculationThreadIDs[i], CalculationThread);
	}
}

void JitterManager::RunCreationOfGridAsync()
{
	GridInitData_Jitter* InputData = new GridInitData_Jitter();

	InputData->ShiftX = ShiftX;
	InputData->ShiftY = ShiftY;
	InputData->ShiftZ = ShiftZ;
	InputData->GridScale = GridScale;

	MeasurementGrid* OutputData = new MeasurementGrid();
	LastUsedGrid = OutputData;

	THREAD_POOL.Execute(RunCalculationOnGridAsync, InputData, OutputData, AfterCalculationFinishGridCallback);
}

void JitterManager::RunCalculationOnGridAsync(void* InputData, void* OutputData)
{
	GridInitData_Jitter* Input = reinterpret_cast<GridInitData_Jitter*>(InputData);
	MeasurementGrid* Output = reinterpret_cast<MeasurementGrid*>(OutputData);

	FEAABB FinalAABB = JITTER_MANAGER.GetAABBForJitteredGrid(Input, JITTER_MANAGER.GetResolutionInM());
	Output->Init(FinalAABB, JITTER_MANAGER.GetResolutionInM());

	Output->FillCellsWithTriangleInfo();
	TIME.BeginTimeStamp("Calculate CurrentFunc");
	Output->RunOnAllNodes(JITTER_MANAGER.CurrentFunc);
	Output->TimeTakenToCalculate = static_cast<float>(TIME.EndTimeStamp("Calculate CurrentFunc"));

	Output->bFullyLoaded = true;
}

void JitterManager::AfterCalculationFinishGridCallback(void* OutputData)
{
	MeasurementGrid* Input = reinterpret_cast<MeasurementGrid*>(OutputData);

	JITTER_MANAGER.LastUsedGrid = Input;
	JITTER_MANAGER.JitterDoneCount++;

	JITTER_MANAGER.MoveResultDataFromGrid(JITTER_MANAGER.LastUsedGrid);
	if (JITTER_MANAGER.JitterDoneCount < JITTER_MANAGER.JitterToDoCount)
	{
		delete JITTER_MANAGER.LastUsedGrid;
		JITTER_MANAGER.LastUsedGrid = nullptr;
	}
	else
	{
		OnCalculationsEnd();
	}
}

void JitterManager::MoveResultDataFromGrid(MeasurementGrid* Grid)
{
	const size_t ElementCount = Grid == nullptr ? 0 : Grid->GetElementCount();
	if (ElementCount == 0)
		return;

	if (bShouldKeepPerJitterResult)
		PerJitterResult.push_back(std::vector<float>(ElementCount));

	Result.resize(ElementCount);
	CorrectValuesCounters.resize(ElementCount);

	const bool bLastJitter = JITTER_MANAGER.JitterDoneCount >= JITTER_MANAGER.JitterToDoCount;
	Grid->RunOnElementValues([&](size_t FirstIndex, const std::vector<float>& Values) {
		for (size_t j = 0; j < Values.size(); j++)
		{
			const size_t i = FirstIndex + j;
			const float Value = isnan(Values[j]) ? FallbackValue : Values[j];

			// We will save all results. Even if they are not correct.
			if (bShouldKeepPerJitterResult)
				PerJitterResult.back()[i] = Value;

			// And if user defined function is not nullptr, we will check if we should ignore this value.
			if (IgnoreValueFunc == nullptr || !IgnoreValueFunc(Value))
			{
				Result[i] += Value;
				CorrectValuesCounters[i]++;
			}

			if (bLastJitter)
				Result[i] = CorrectValuesCounters[i] == 0 ? FallbackValue : Result[i] / CorrectValuesCounters[i];
		}
	});
}

void JitterManager::OnCalculationsStart()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	delete JITTER_MANAGER.LastUsedGrid;
	JITTER_MANAGER.LastUsedGrid = nullptr;

	timeBeginPeriod(1);
	JITTER_MANAGER.Result.clear();
	JITTER_MANAGER.PerJitterResult.clear();
	JITTER_MANAGER.JitterDoneCount = 0;
	JITTER_MANAGER.CorrectValuesCounters.resize(0);

	TIME.BeginTimeStamp("JitterCalculateTotal");
	JITTER_MANAGER.StartTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);

	for (size_t i = 0; i < JITTER_MANAGER.OnCalculationsStartCallbacks.size(); i++)
	{
		if (JITTER_MANAGER.OnCalculationsStartCallbacks[i] != nullptr)
			JITTER_MANAGER.OnCalculationsStartCallbacks[i]();
	}
}

void JitterManager::OnCalculationsEnd()
{
	timeEndPeriod(1);
	if (APPLICATION.GetMainWindow() != nullptr)
		glfwMakeContextCurrent(APPLICATION.GetMainWindow()->GetGlfwWindow());

	std::vector<unsigned char>().swap(JITTER_MANAGER.CorrectValuesCounters);
	JITTER_MANAGER.IgnoreValueFunc = nullptr;
	JITTER_MANAGER.FallbackValue = 1.0f;

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	DataLayer* NewLayer = new DataLayer({ ActiveObject->GetID() });
	NewLayer->ElementsToData = std::move(JITTER_MANAGER.Result);

	NewLayer->DebugInfo = new DataLayerDebugInfo();
	NewLayer->DebugInfo->Type = "JitterDataLayerDebugInfo";
	NewLayer->DebugInfo->AddEntry("Start time", JITTER_MANAGER.StartTime);
	uint64_t EndTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_NANOSECONDS);
	NewLayer->DebugInfo->AddEntry("End time", EndTime);
	NewLayer->DebugInfo->AddEntry("Time taken", TIME.TimeToFormattedString(EndTime - JITTER_MANAGER.StartTime));
	NewLayer->DebugInfo->AddEntry("Jitter count", JITTER_MANAGER.JitterDoneCount);
	NewLayer->DebugInfo->AddEntry("Resolution used", std::to_string(JITTER_MANAGER.GetResolutionInM()) + " m.");

	JITTER_MANAGER.LastTimeTookForCalculation = float(TIME.EndTimeStamp("JitterCalculateTotal"));

	for (size_t i = 0; i < JITTER_MANAGER.OnCalculationsEndCallbacks.size(); i++)
	{
		if (JITTER_MANAGER.OnCalculationsEndCallbacks[i] != nullptr)
			JITTER_MANAGER.OnCalculationsEndCallbacks[i](NewLayer);
	}
	JITTER_MANAGER.PerJitterResult.clear();

	for (size_t i = 0; i < JITTER_MANAGER.LastUsedJitterSettings.size(); i++)
	{
		NewLayer->DebugInfo->AddEntry("Jitter " + std::to_string(i) + " ShiftX", JITTER_MANAGER.LastUsedJitterSettings[i].ShiftX);
		NewLayer->DebugInfo->AddEntry("Jitter " + std::to_string(i) + " ShiftY", JITTER_MANAGER.LastUsedJitterSettings[i].ShiftY);
		NewLayer->DebugInfo->AddEntry("Jitter " + std::to_string(i) + " ShiftZ", JITTER_MANAGER.LastUsedJitterSettings[i].ShiftZ);
		NewLayer->DebugInfo->AddEntry("Jitter " + std::to_string(i) + " GridScale", JITTER_MANAGER.LastUsedJitterSettings[i].GridScale);
	}
}

void JitterManager::SetOnCalculationsStartCallback(std::function<void()> Func)
{
	OnCalculationsStartCallbacks.push_back(Func);
}

void JitterManager::SetOnCalculationsEndCallback(std::function<void(DataLayer*)> Func)
{
	OnCalculationsEndCallbacks.push_back(Func);
}

std::vector<std::vector<float>> JitterManager::GetPerJitterResult()
{
	return JITTER_MANAGER.PerJitterResult;
}

MeasurementGrid* JitterManager::GetLastUsedGrid()
{
	return LastUsedGrid;
}

std::vector<GridInitData_Jitter> JitterManager::GetLastUsedJitterSettings()
{
	return LastUsedJitterSettings;
}

int JitterManager::GetDebugJitterToDoCount()
{
	return DebugJitterToDoCount;
}

void JitterManager::SetDebugJitterToDoCount(int NewValue)
{
	// Deactivate feature.
	if (NewValue == -1)
	{
		DebugJitterToDoCount = -1;
		return;
	}

	if (NewValue > 0 && NewValue < SphereJitter.size())
		DebugJitterToDoCount = NewValue;
}

void JitterManager::SetIgnoreValueFunction(std::function<bool(float Value)> Func)
{
	IgnoreValueFunc = Func;
}

void JitterManager::SetFallbackValue(float NewValue)
{
	FallbackValue = NewValue;
}

void JitterManager::CalculateOnEntireObject(std::function<void(GridNode* CurrentNode)> Func)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	if (Func == nullptr)
		return;

	OnCalculationsStart();
	CurrentFunc = Func;
	bShouldKeepPerJitterResult = true;

	JitterToDoCount = 1;
	PerObjectData[ActiveObject->GetID()].ResolutionInM = -1.0f;

	LastUsedJitterSettings.clear();
	LastUsedJitterSettings.resize(1);

	ShiftX = 0.0f;
	ShiftY = 0.0f;
	ShiftZ = 0.0f;
	GridScale = 1.0f;

	LastUsedJitterSettings[0].ShiftX = ShiftX;
	LastUsedJitterSettings[0].ShiftY = ShiftY;
	LastUsedJitterSettings[0].ShiftZ = ShiftZ;
	LastUsedJitterSettings[0].GridScale = GridScale;

	GridInitData_Jitter* InputData = new GridInitData_Jitter();

	InputData->ShiftX = ShiftX;
	InputData->ShiftY = ShiftY;
	InputData->ShiftZ = ShiftZ;
	InputData->GridScale = GridScale;

	MeasurementGrid* OutputData = new MeasurementGrid();
	LastUsedGrid = OutputData;

	RunCalculationOnEntireObject(OutputData);
	AfterCalculationFinishGridCallback(OutputData);

	JITTER_MANAGER.SetResolutionInM(JITTER_MANAGER.GetLowestPossibleResolution());
}

void JitterManager::RunCalculationOnEntireObject(MeasurementGrid* ResultGrid)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	ResourceAnalysisData* AnalysisData = ActiveObject->GetAnalysisData();
	if (AnalysisData == nullptr)
		return;

	glm::mat4 TransformMatrix = glm::identity<glm::mat4>();
	TransformMatrix = glm::scale(TransformMatrix, glm::vec3(DEFAULT_GRID_SIZE + GRID_VARIANCE / 100.0f));
	FEAABB AABBToUse = AnalysisData->GetAABB();

	const glm::vec3 Center = AABBToUse.GetCenter();
	const FEAABB GridAABB = FEAABB(Center - glm::vec3(AABBToUse.GetLongestAxisLength() / 2.0f), Center + glm::vec3(AABBToUse.GetLongestAxisLength() / 2.0f));
	AABBToUse = GridAABB;

	ResultGrid->Init(AABBToUse, -1);

	ActiveObject->GetType() == DATA_SOURCE_TYPE::MESH ? ResultGrid->FillCellsWithTriangleInfo() : ResultGrid->FillCellsWithPointInfo();
	TIME.BeginTimeStamp("Calculate CurrentFunc");
	ResultGrid->RunOnAllNodes(JITTER_MANAGER.CurrentFunc);
	ResultGrid->TimeTakenToCalculate = static_cast<float>(TIME.EndTimeStamp("Calculate CurrentFunc"));

	ResultGrid->bFullyLoaded = true;
}

std::string JitterManager::GetCurrentJitterVectorSetName()
{
	return CurrentJitterVectorSetName;
}

void JitterManager::SetCurrentJitterVectorSetName(std::string Name)
{
	CurrentJitterVectorSetName = Name;
}

std::vector<std::string> JitterManager::GetJitterVectorSetNames()
{
	return JitterVectorSetNames;
}

void JitterManager::AdjustOutliers(std::vector<float>& Data, float LowerPercentile, float UpperPercentile)
{
	if (Data.empty()) return;

	if (LowerPercentile == 0.0f && UpperPercentile == 1.0f)
		return;

	std::vector<float> SortedData = Data;

	// Calculate positions for lower and upper outliers
	int LowerOutlierPosition = static_cast<int>(SortedData.size() * LowerPercentile);
	int UpperOutlierPosition = static_cast<int>(SortedData.size() * UpperPercentile);

	if (LowerOutlierPosition < 0)
		LowerOutlierPosition = 0;

	if (LowerOutlierPosition >= SortedData.size())
		LowerOutlierPosition = static_cast<int>(SortedData.size() - 1);

	if (UpperOutlierPosition < 0)
		UpperOutlierPosition = 0;

	if (UpperOutlierPosition >= SortedData.size())
		UpperOutlierPosition = static_cast<int>(SortedData.size() - 1);

	if (LowerOutlierPosition == UpperOutlierPosition)
		return;

	if (LowerOutlierPosition < 0 || LowerOutlierPosition > Data.size())
		return;

	if (UpperOutlierPosition < 0 || UpperOutlierPosition > Data.size())
		return;

	// Only values at these positions are needed, so data is not sorted in full.
	std::nth_element(SortedData.begin(), SortedData.begin() + UpperOutlierPosition, SortedData.end());
	std::nth_element(SortedData.begin(), SortedData.begin() + UpperOutlierPosition - 1, SortedData.begin() + UpperOutlierPosition);
	if (LowerOutlierPosition + 1 < UpperOutlierPosition)
	{
		std::nth_element(SortedData.begin(), SortedData.begin() + LowerOutlierPosition, SortedData.begin() + UpperOutlierPosition - 1);
		std::nth_element(SortedData.begin() + LowerOutlierPosition + 1, SortedData.begin() + LowerOutlierPosition + 1, SortedData.begin() + UpperOutlierPosition - 1);
	}

	// Get the values for outlier thresholds
	float LowerOutlierValue = SortedData[LowerOutlierPosition];
	float UpperOutlierValue = SortedData[UpperOutlierPosition];

	// Get the new min and max values (just inside the outlier thresholds)
	float NewMin = SortedData[LowerOutlierPosition + 1];
	float NewMax = SortedData[UpperOutlierPosition - 1];

	// Adjust the data
	for (int i = 0; i < Data.size(); i++)
	{
		if (Data[i] <= LowerOutlierValue && LowerPercentile > 0.0f)
		{
			Data[i] = NewMin;
		}
		else if (Data[i] >= UpperOutlierValue)
		{
			Data[i] = NewMax;
		}
	}
}

float JitterManager::GetValueThatHaveAtLeastThisPercentOfArea(std::vector<float>& Data, std::vector<float>& CorrespondingAreaData, float PortionOfTotalArea)
{
	float Result = FLT_MAX;

	if (Data.empty() || CorrespondingAreaData.empty())
		return Result;

	struct AreaAndData
	{
		float Area;
		float Data;

		bool operator<(const AreaAndData& Other) const
		{
			return Data < Other.Data;
		}
	};

	float TotalArea = 0.0f;
	std::vector<AreaAndData> SortedAreaWithData;
	SortedAreaWithData.reserve(Data.size());
	for (size_t i = 0; i < Data.size(); i++)
	{
		SortedAreaWithData.push_back({ CorrespondingAreaData[i], Data[i] });
		TotalArea += CorrespondingAreaData[i];
	}

	std::sort(SortedAreaWithData.begin(), SortedAreaWithData.end());

	if (TotalArea <= 0.0f)
		return Result;

	float CurrentArea = 0.0f;
	for (int i = static_cast<int>(SortedAreaWithData.size() - 1); i >= 0; i--)
	{
		CurrentArea += SortedAreaWithData[i].Area;

		// If we have reached the portion of the total area we are looking for
		if (CurrentArea >= TotalArea * PortionOfTotalArea)
		{
			Result = SortedAreaWithData[i].Data;
			break;
		}
	}

	return Result;
}

float JitterManager::FindStandardDeviation(const std::vector<float>& DataPoints)
{
	float Mean = 0.0f;
	for (int i = 0; i < DataPoints.size(); i++)
	{
		Mean += DataPoints[i];
	}
	Mean /= DataPoints.size();

	float Variance = 0.0f;
	for (int i = 0; i < DataPoints.size(); i++)
	{
		const float Deviation = DataPoints[i] - Mean;
		Variance += Deviation * Deviation;
	}
	Variance /= DataPoints.size();

	return std::sqrt(Variance);
}

std::vector<float> JitterManager::ProduceStandardDeviationData()
{
	std::vector<float> Result;

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return Result;

	MeshAnalysisData* CurrentMeshAnalysisData = ActiveObject->GetMeshAnalysisData();
	if (CurrentMeshAnalysisData == nullptr)
		return Result;

	if (PerJitterResult.empty())
		return Result;

	Result.reserve(CurrentMeshAnalysisData->Triangles.size());
	std::vector<float> CurrentTriangleResults(JitterToDoCount);
	for (int i = 0; i < CurrentMeshAnalysisData->Triangles.size(); i++)
	{
		for (int j = 0; j < JitterToDoCount; j++)
		{
			CurrentTriangleResults[j] = PerJitterResult[j][i];
		}

		Result.push_back(FindStandardDeviation(CurrentTriangleResults));
	}

	return Result;
}

FEAABB JitterManager::GetAABBForJitteredGrid(GridInitData_Jitter* Settings, float CurrentResolutionInM)
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return FEAABB();

	ResourceAnalysisData* AnalysisData = ActiveObject->GetAnalysisData();
	if (AnalysisData == nullptr)
		return FEAABB();

	FEAABB GeometryAABB = AnalysisData->GetAABB();
	FEAABB FinalAABB = GeometryAABB;

	glm::mat4 TransformMatrix = glm::identity<glm::mat4>();
	TransformMatrix = glm::translate(TransformMatrix, AnalysisData->Position->GetPosition());
	TransformMatrix = glm::scale(TransformMatrix, glm::vec3(Settings->GridScale));
	FinalAABB = FinalAABB.Transform(TransformMatrix);

	const glm::vec3 Center = GeometryAABB.GetCenter() + glm::vec3(Settings->ShiftX, Settings->ShiftY, Settings->ShiftZ) * CurrentResolutionInM;
	const FEAABB GridAABB = FEAABB(Center - glm::vec3(FinalAABB.GetLongestAxisLength() / 2.0f), Center + glm::vec3(FinalAABB.GetLongestAxisLength() / 2.0f));
	FinalAABB = GridAABB;

	return FinalAABB;
}