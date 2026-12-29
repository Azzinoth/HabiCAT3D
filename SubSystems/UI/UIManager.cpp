#include "UIManager.h"
using namespace FocalEngine;
#include "../ScreenshotManager.h"
#include "../UpdateManager.h"

UIManager::UIManager()
{
	HeatMapColorRange.SetPosition(ImVec2(0, 20));

	Histogram.SetSize(ImVec2(300, 180));
	Histogram.SetPosition(ImVec2(20, 60));

	HistogramSelectRegionMin.SetColor(ImVec4(0.0f, 0.8f, 0.0f, 1.0f));
	HistogramSelectRegionMin.SetOrientation(true);

	HistogramSelectRegionMax.SetColor(ImVec4(0.8f, 0.0f, 0.0f, 1.0f));
	HistogramSelectRegionMax.SetOrientation(true);

	JITTER_MANAGER.SetOnCalculationsStartCallback(OnJitterCalculationsStart);
	JITTER_MANAGER.SetOnCalculationsEndCallback(OnJitterCalculationsEnd);

	ANALYSIS_OBJECT_MANAGER.AddOnObjectLoadCallback(UIManager::OnNewObjectLoaded);
	LAYER_MANAGER.AddActiveLayerChangedCallback(UIManager::OnLayerChange);
	ANNOTATION_MANAGER.AddOnAnnotationColorChangedCallback(UIManager::OnAnnotationColorChanged);

	LAYER_RASTERIZATION_MANAGER.SetOnCalculationsStartCallback(OnLayerRasterizationCalculationsStart);
	LAYER_RASTERIZATION_MANAGER.SetOnCalculationsEndCallback(OnLayerRasterizationCalculationsEnd);

	AddNewLayerIcon = RESOURCE_MANAGER.LoadPNGTexture("Resources/AddNewLayer.png");

	const char* ImGuiIniFile = ImGui::GetIO().IniFilename;
	bHadImGuiIniFileAtStartup = ImGuiIniFile != nullptr && FILE_SYSTEM.DoesFileExist(ImGuiIniFile);
}

UIManager::~UIManager() {}

void UIManager::SetUpDocking()
{
	DockspaceID = ImGui::DockSpaceOverViewport(0U, ImGui::GetMainViewport());
	if (!bHadImGuiIniFileAtStartup && DockspaceID != 0)
	{
		bHadImGuiIniFileAtStartup = true;
		ImGui::DockBuilderRemoveNode(DockspaceID);
		ImGui::DockBuilderAddNode(DockspaceID, ImGuiDockNodeFlags_DockSpace);
		ImGui::DockBuilderSetNodeSize(DockspaceID, ImGui::GetMainViewport()->Size);

		// Split ratio is a fraction of the node being split.
		ImGuiID CenterID;
		ImGuiID BottomID;
		ImGuiID RightID;
		ImGuiID RightTopID;
		ImGuiID RightBottomID;

		ImGui::DockBuilderSplitNode(DockspaceID, ImGuiDir_Right, 0.275f, &RightID, &CenterID);
		ImGui::DockBuilderSplitNode(CenterID, ImGuiDir_Down, 0.4f, &BottomID, &CenterID);
		ImGui::DockBuilderSplitNode(RightID, ImGuiDir_Up, 0.3f, &RightTopID, &RightBottomID);

		ImGui::DockBuilderDockWindow("Scene", CenterID);
		ImGui::DockBuilderDockWindow("Histogram", BottomID);
		ImGui::DockBuilderDockWindow("Objects", RightTopID);
		ImGui::DockBuilderDockWindow("Inspector", RightBottomID);

		ImGui::DockBuilderFinish(DockspaceID);
	}
}

ImGuiID UIManager::GetDockspaceID() const
{
	return DockspaceID;
}

void UIManager::Render()
{
	if (APPLICATION.GetMainWindow() == nullptr)
		return;
	
	if (bPreviousFrameWindowWasNull)
		bPreviousFrameWindowWasNull = false;

	if (SCREENSHOT_MANAGER.IsActive())
	{
		RenderLegend();
		return;
	}

	if (ImGui::BeginMainMenuBar())
	{
		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("Load..."))
			{
				FILE_SYSTEM.OpenFileDialog(RUGOSITY_LOAD_FILE_FILTER, [](const std::string& FilePath) {
					if (FilePath.empty())
						return;

					WAIT_MODAL_POPUP.OpenPopup("Loading Resource", "Please wait while the resource is being loaded...", [FilePath]() {
						ANALYSIS_OBJECT_MANAGER.LoadResource(FilePath);
					});
				});
			}

			size_t ObjectCount = ANALYSIS_OBJECT_MANAGER.GetAnalysisObjectCount();
			if (ObjectCount == 0)
				ImGui::BeginDisabled();

			if (ImGui::MenuItem("Save..."))
				ANALYSIS_OBJECT_MANAGER.SaveToRUGFileAskForFilePath();

			if (ObjectCount == 0)
				ImGui::EndDisabled();

			ImGui::Separator();

			if (ImGui::MenuItem("Close all"))
				ANALYSIS_OBJECT_MANAGER.ClearAll();

			if (ImGui::MenuItem("Exit"))
				APPLICATION.Close();

			ImGui::EndMenu();
		}

		if (ImGui::MenuItem("Advanced Settings", nullptr, SETTINGS_WINDOW.bVisible))
			SETTINGS_WINDOW.bVisible = !SETTINGS_WINDOW.bVisible;

		if (ImGui::BeginMenu("Info"))
		{
			if (ImGui::MenuItem("About..."))
				ShowAboutDialog();

			ImGui::EndMenu();
		}

		ImGui::EndMainMenuBar();
	}

	SCENE_WINDOW.Render();
	OBJECT_VIEWER_WINDOW.Render();

	DataLayer* ActiveLayer = LAYER_MANAGER.GetActiveLayer();
	if (ActiveLayer != nullptr)
	{
		if (ActiveLayer->GetType() == LAYER_TYPE::INTERPOLATION)
			UI.HeatMapColorRange.bRenderSlider = !ActiveLayer->GetInterpolationData()->IsMinMaxInterpolationEnabled();
	}

	UI_INSPECTOR.Render();
	SETTINGS_WINDOW.UpdateVR();
	SETTINGS_WINDOW.Render();
	RenderLegend();
	RenderLayerTabs();
	RenderHistogramWindow();
	RenderAboutWindow();
	UPDATE_MANAGER.Render();

	NEW_LAYER_WINDOW.Render();
	LOAD_PHOTOGRAMMETRY_WINDOW.Render();
	ANNOTATION_MANAGER.Render();
	WAIT_MODAL_POPUP.Render();
	RenderMessageWindow();

	if (UI.bShouldOpenProgressPopup)
	{
		UI.bShouldOpenProgressPopup = false;
		ImGui::OpenPopup("Calculating...");
	}

	ImGui::SetNextWindowSize(ImVec2(300, 65));
	if (ImGui::BeginPopupModal("Calculating...", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		int WindowW = 0;
		int WindowH = 0;
		APPLICATION.GetMainWindow()->GetSize(&WindowW, &WindowH);

		ImGui::SetWindowPos(ImVec2(WindowW / 2.0f - ImGui::GetWindowWidth() / 2.0f, WindowH / 2.0f - ImGui::GetWindowHeight() / 2.0f));
		UpdateProgressModalPopupCurrentValue();
		std::string ProgressText = "Progress: " + std::to_string(ProgressModalPopupCurrentValue * 100.0f);
		ProgressText += " %%";
		ImGui::SetCursorPosX(90);
		ImGui::Text(ProgressText.c_str());

		std::string TimeToFinish = "Time left: " + TIME.TimeToFormattedString(JITTER_MANAGER.GetTimeToFinishInMS(), FE_TIME_RESOLUTION_MILLISECONDS);
		int TextWidth = static_cast<int>(ImGui::CalcTextSize(TimeToFinish.c_str()).x);
		ImGui::SetCursorPosX(300 / 2.0f - TextWidth / 2.0f);
		ImGui::Text(TimeToFinish.c_str());

		if (bShouldCloseProgressPopup)
			ImGui::CloseCurrentPopup();

		ImGui::EndPopup();
	}
}

void UIManager::OnNewObjectLoaded(AnalysisObject* NewObject)
{
	SETTINGS_WINDOW.AdjustCameraNearFarPlanes();
	SETTINGS_WINDOW.FocusCameraOnObject();

	UI.Histogram.Clear();
	UI.HeatMapColorRange.Clear();

	LAYER_RASTERIZATION_MANAGER.ClearAllData();
	float ResolutionInMeters = LAYER_RASTERIZATION_MANAGER.GetResolutionInMetersBasedOnResolutionInPixels(512);
	if (ResolutionInMeters > 0.0f)
		LAYER_RASTERIZATION_MANAGER.SetResolutionInMeters(ResolutionInMeters);
}

void UIManager::OnJitterCalculationsStart()
{
	UI.bJitterCalculationsInProgress = true;
	UI.bShouldCloseProgressPopup = false;
	UI.bShouldOpenProgressPopup = true;
}

void UIManager::OnJitterCalculationsEnd(DataLayer* NewLayer)
{
	UI.bShouldCloseProgressPopup = true;
	UI.bJitterCalculationsInProgress = false;
}

static auto CompareColormapValue = [](float Value) {

	Value = Value * 2.0f - 1.0f;

	static auto Mix = [](glm::vec3 FirstColor, glm::vec3 SecondColor, float Factor) {
		return glm::vec3(FirstColor.x + (SecondColor.x - FirstColor.x) * Factor,
						 FirstColor.y + (SecondColor.y - FirstColor.y) * Factor,
						 FirstColor.z + (SecondColor.z - FirstColor.z) * Factor);
	};

	// Define the colors
	glm::vec3 ColorNegative = glm::vec3(0.0, 0.0, 1.0); // Blue for negative
	glm::vec3 ColorNeutral = glm::vec3(1.0, 1.0, 1.0);  // White for zero
	glm::vec3 ColorPositive = glm::vec3(1.0, 0.0, 0.0); // Red for positive

	glm::vec3 FinalColor;
	// Interpolate between the colors based on the factor
	if (Value < 0)
	{
		// Interpolate between blue and white for negative values
		FinalColor = Mix(ColorNeutral, ColorNegative, -Value);
	}
	else
	{
		// Interpolate between white and red for positive values
		FinalColor = Mix(ColorNeutral, ColorPositive, Value);
	}

	return glm::vec3(FinalColor.x, FinalColor.y, FinalColor.z);
};

static auto RainbowScaledColor = [](float Value) {
	Value = 1.0f - Value;
	Value *= 6.0f;
	const int sextant = int(Value);
	const float vsf = Value - sextant;
	const float mid1 = vsf;
	const float mid2 = 1.0f - vsf;

	glm::vec3 result = glm::vec3(1, 0, 0);

	switch (sextant)
	{
	case 0:
		result.x = 1;
		result.y = 0;
		result.z = 0;
		break;
	case 1:
		result.x = 1;
		result.y = mid1;
		result.z = 0;
		break;
	case 2:
		result.x = mid2;
		result.y = 1;
		result.z = 0;
		break;
	case 3:
		result.x = 0;
		result.y = 1;
		result.z = mid1;
		break;
	case 4:
		result.x = 0;
		result.y = mid2;
		result.z = 1;
		break;
	case 5:
		result.x = mid1;
		result.y = 0;
		result.z = 1;
		break;
	}

	return ImColor(int(result.x * 255), int(result.y * 255), int(result.z * 255), 255);
};

void UIManager::RenderLegend()
{
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImVec2 ScenePosition = SCENE_WINDOW.GetContentPosition();
	ImGui::SetNextWindowPos(ImVec2(ScenePosition.x + 2.0f, ScenePosition.y + 1.0f));
	ImGui::SetNextWindowSize(ImVec2(150.0f, DEVELOPER_MODE.IsOn() ? 700.0f : 670.0f));
	ImGui::Begin("Heat map legend", nullptr,
									ImGuiWindowFlags_NoMove |
									ImGuiWindowFlags_NoResize |
									ImGuiWindowFlags_NoCollapse |
									ImGuiWindowFlags_NoScrollbar |
									(SCREENSHOT_MANAGER.IsActive() ? ImGuiWindowFlags_NoBackground : ImGuiWindowFlags_None) |
									(SCREENSHOT_MANAGER.IsActive() ? ImGuiWindowFlags_NoTitleBar : ImGuiWindowFlags_None));

	if (HeatMapColorRange.GetColorRangeFunction() == nullptr)
		HeatMapColorRange.SetColorRangeFunction(GetTurboColorMap);

	DataLayer* ActiveLayer = LAYER_MANAGER.GetActiveLayer();

	static bool bLastFrameActiveLayerWasValid = false;
	if (bLastFrameActiveLayerWasValid && ActiveLayer == nullptr)
		HeatMapColorRange.Clear();

	bLastFrameActiveLayerWasValid = ActiveLayer != nullptr;

	if (SCREENSHOT_MANAGER.IsActive() && ActiveLayer != nullptr)
	{
		if (ActiveLayer->GetMin() == ActiveLayer->GetMax())
		{
			HeatMapColorRange.Legend.SetDummyValues();
		}
		else
		{
			HeatMapColorRange.Legend.Clear();
			HeatMapColorRange.Legend.SetCaption(1.0f, UI_CORE.TruncateAfterDot(std::to_string(ActiveLayer->GetMin() + (ActiveLayer->GetMax() - ActiveLayer->GetMin()) * HeatMapColorRange.GetSliderValue())));
			const float MiddleOfUsedRange = (HeatMapColorRange.GetSliderValue() + ActiveLayer->MinVisible / ActiveLayer->GetMax()) / 2.0f;
			HeatMapColorRange.Legend.SetCaption(0.0f, UI_CORE.TruncateAfterDot(std::to_string(ActiveLayer->MinVisible)));
		}
	}

	HeatMapColorRange.Render(SCREENSHOT_MANAGER.IsActive());

	if (SCREENSHOT_MANAGER.IsActive())
	{
		ImGui::End();
		ImGui::PopStyleVar(2);
		return;
	}

	static char CurrentRugosityMax[1024];
	static char CurrentRugosityMin[1024];
	static float LastValue = HeatMapColorRange.GetSliderValue();
	static float LastMinVisible = FLT_MAX;

	if (ActiveLayer != nullptr)
	{
		if (ActiveLayer->GetMin() == ActiveLayer->GetMax())
		{
			HeatMapColorRange.Legend.SetDummyValues();
		}
		else
		{
			if (abs(ActiveLayer->GetMax()) < 100000 && LastValue != HeatMapColorRange.GetSliderValue())
			{
				LastValue = HeatMapColorRange.GetSliderValue();
				strcpy_s(CurrentRugosityMax, UI_CORE.TruncateAfterDot(std::to_string(ActiveLayer->GetMin() + (ActiveLayer->GetMax() - ActiveLayer->GetMin()) * HeatMapColorRange.GetSliderValue())).c_str());
			}

			if (LastMinVisible != ActiveLayer->MinVisible)
			{
				LastMinVisible = ActiveLayer->MinVisible;
				strcpy_s(CurrentRugosityMin, UI_CORE.TruncateAfterDot(std::to_string(ActiveLayer->MinVisible)).c_str());
			}

			HeatMapColorRange.Legend.Clear();
			HeatMapColorRange.Legend.SetCaption(1.0f, "max: " + UI_CORE.TruncateAfterDot(std::to_string(ActiveLayer->GetMax())));

			HeatMapColorRange.Legend.SetCaption(HeatMapColorRange.GetSliderValue(), /*"current: " +*/ UI_CORE.TruncateAfterDot(std::to_string(ActiveLayer->GetMin() + (ActiveLayer->GetMax() - ActiveLayer->GetMin()) * HeatMapColorRange.GetSliderValue())));

			const float MiddleOfUsedRange = (HeatMapColorRange.GetSliderValue() + ActiveLayer->MinVisible / ActiveLayer->GetMax()) / 2.0f;
			HeatMapColorRange.Legend.SetCaption(0.0f, "min: " + UI_CORE.TruncateAfterDot(std::to_string(ActiveLayer->MinVisible)));

			ActiveLayer->MaxVisible = ActiveLayer->GetMin() + (ActiveLayer->GetMax() - ActiveLayer->GetMin()) * HeatMapColorRange.GetSliderValue();
			if (ActiveLayer->MinVisible > ActiveLayer->MaxVisible)
				ActiveLayer->MinVisible = ActiveLayer->MaxVisible;
		}
	}

	bool bShouldDisable = false;
	if (ActiveLayer != nullptr && ActiveLayer->GetType() == LAYER_TYPE::INTERPOLATION)
	{
		LayerInterpolationData* InterpolationData = ActiveLayer->GetInterpolationData();
		if (InterpolationData != nullptr)
			bShouldDisable = InterpolationData->IsMinMaxInterpolationEnabled();
	}

	if (ActiveLayer == nullptr || bShouldDisable)
		ImGui::BeginDisabled();

	ImGui::SetCursorPosX(10);
	ImGui::SetCursorPosY(642);
	ImGui::SetNextItemWidth(62);
	if (ImGui::InputText("##CurrentRugosityMax", CurrentRugosityMax, IM_ARRAYSIZE(CurrentRugosityMax), ImGuiInputTextFlags_EnterReturnsTrue) ||
		ImGui::IsMouseClicked(0) && !ImGui::IsItemHovered() || ImGui::GetFocusID() != ImGui::GetID("##CurrentRugosityMax"))
	{
		
	}

	ImGui::SameLine();
	if (ImGui::Button("Set", ImVec2(62, 19)) && ActiveLayer != nullptr)
	{
		float NewValue = float(atof(CurrentRugosityMax));
		if (NewValue < ActiveLayer->GetMin())
			NewValue = ActiveLayer->GetMin();

		if (NewValue < ActiveLayer->MinVisible)
			NewValue = ActiveLayer->MinVisible;

		HeatMapColorRange.SetSliderValue((NewValue - ActiveLayer->GetMin()) / float(ActiveLayer->GetMax() - ActiveLayer->GetMin()));
	}
	UI_CORE.ShowToolTip("Set the value that the top of the color scale represents.");

	if (DEVELOPER_MODE.IsOn())
	{
		ImGui::SetCursorPosX(10);
		ImGui::SetCursorPosY(665);
		ImGui::SetNextItemWidth(62);
		ImGui::InputText("##CurrentRugosityMin", CurrentRugosityMin, IM_ARRAYSIZE(CurrentRugosityMin), ImGuiInputTextFlags_EnterReturnsTrue);

		ImGui::SameLine();
		if (ImGui::Button("Set##Min", ImVec2(62, 19)) && ActiveLayer != nullptr)
		{
			float NewValue = float(atof(CurrentRugosityMin));
			if (NewValue < ActiveLayer->GetMin())
				NewValue = ActiveLayer->GetMin();

			if (NewValue > ActiveLayer->MaxVisible)
				NewValue = ActiveLayer->MaxVisible;

			ActiveLayer->MinVisible = NewValue;
		}
		UI_CORE.ShowToolTip("Set the value that the bottom of the color scale represents.");
	}
	else if (ActiveLayer != nullptr)
	{
		ActiveLayer->MinVisible = ActiveLayer->GetMin();
	}

	if (ActiveLayer == nullptr || bShouldDisable)
		ImGui::EndDisabled();

	ImGui::PopStyleVar();
	ImGui::PopStyleVar();
	ImGui::End();
}

void UIManager::GetUsableSpaceForLayerList(ImVec2& UsableSpaceStart, ImVec2& UsableSpaceEnd)
{
	ImGuiWindow* LegendWindow = ImGui::FindWindowByName("Heat map legend");

	UsableSpaceStart = SCENE_WINDOW.GetContentPosition();
	UsableSpaceEnd = ImVec2(UsableSpaceStart.x + SCENE_WINDOW.GetContentSize().x, UsableSpaceStart.y + SCENE_WINDOW.GetContentSize().y);
	if (LegendWindow != nullptr)
		UsableSpaceStart.x = LegendWindow->Pos.x + LegendWindow->SizeFull.x;
}

ImVec2 UIManager::GetLayerListButtonSize(std::string ButtonText)
{
	ImVec2 Result;

	ImVec2 TextSize = ImGui::CalcTextSize(ButtonText.c_str());
	Result.x = TextSize.x + GImGui->Style.FramePadding.x * 2.0f;
	Result.y = TextSize.y + GImGui->Style.FramePadding.y * 2.0f;

	return TextSize;
}

int UIManager::TotalWidthNeededForLayerList(int ButtonUsed)
{
	int Result = 0;
	const int ButtonSpacing = 6;
	const int FirstLastButtonPadding = 4;

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return Result;

	ButtonUsed = static_cast<int>(std::min(size_t(ButtonUsed), ActiveObject->Layers.size()));

	if (ButtonUsed == 0)
		return Result;

	Result += static_cast<int>(GetLayerListButtonSize("No Layer").x + 16);
	for (int i = 0; i < ButtonUsed; i++)
	{
		Result += static_cast<int>(GetLayerListButtonSize(ActiveObject->Layers[i]->GetCaption()).x + ButtonSpacing * 2.0f + 4);
	}

	Result += static_cast<int>(FirstLastButtonPadding * 2.0f);
	
	return Result;
}

void UIManager::RenderLayerTabs()
{
	static int RowCount = 1;
	const int ButtonSpacing = 6;
	const int FirstLastButtonPadding = 4;
	const int RowHeight = 26;

	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

	ImVec2 UsableSpaceStart, UsableSpaceEnd;
	GetUsableSpaceForLayerList(UsableSpaceStart, UsableSpaceEnd);

	int UsableSpaceCenter = static_cast<int>(UsableSpaceStart.x + (UsableSpaceEnd.x - UsableSpaceStart.x) / 2.0f);
	int UsableSpaceWidth = static_cast<int>(UsableSpaceEnd.x - UsableSpaceStart.x);

	int TotalWidthNeeded = 0;
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject != nullptr)
		TotalWidthNeeded = TotalWidthNeededForLayerList(static_cast<int>(ActiveObject->Layers.size()));

	if (TotalWidthNeeded == 0)
	{
		if (ActiveObject == nullptr)
		{
			TotalWidthNeeded = static_cast<int>(ImGui::CalcTextSize(NoDataText.c_str()).x + 18);
		}
		else
		{
			TotalWidthNeeded = static_cast<int>(GetLayerListButtonSize("No Layer").x + 16);
			TotalWidthNeeded += static_cast<int>(FirstLastButtonPadding * 2.0f);
		}
	}
	else if (TotalWidthNeeded > UsableSpaceWidth - 10.0f)
	{
		TotalWidthNeeded = static_cast<int>(UsableSpaceWidth - 10.0f);
	}

	const float CurrentWindowW = static_cast<float>(TotalWidthNeeded);
	const float CurrentWindowH = 6.0f + RowHeight * RowCount;

	ImVec2 LayerListWindowPosition = ImVec2(UsableSpaceCenter - CurrentWindowW / 2.0f, UsableSpaceStart.y + 2.0f);
	ImGui::SetNextWindowPos(LayerListWindowPosition);
	ImGui::SetNextWindowSize(ImVec2(CurrentWindowW, CurrentWindowH));
	ImGui::Begin("Layers", nullptr, ImGuiWindowFlags_NoMove |
									ImGuiWindowFlags_NoResize |
									ImGuiWindowFlags_NoCollapse |
									ImGuiWindowFlags_NoScrollbar |
									ImGuiWindowFlags_NoTitleBar);

	ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 3.0f);
	if (ActiveObject == nullptr)
	{
		ImVec2 TextSize = ImGui::CalcTextSize(NoDataText.c_str());

		ImGui::SetCursorPos(ImVec2(CurrentWindowW / 2.0f - TextSize.x / 2.0f, CurrentWindowH / 2.0f - TextSize.y / 2.0f));
		ImGui::Text(NoDataText.c_str());

		ImGui::PopStyleVar(3);
		ImGui::End();

		return;
	}

	int CurrentRow = 0;
	int PreviousButtonWidth = 0;
	int YPosition = static_cast<int>(ImGui::GetCursorPosY() + 7);
	for (int i = -1; i < int(ActiveObject->Layers.size()); i++)
	{
		ImGui::SameLine();
		ImGui::PushStyleColor(ImGuiCol_Button, (ImVec4)ImColor(0.1f, 0.6f, 0.8f));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, (ImVec4)ImColor(0.5f, 0.7f, 0.8f));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, (ImVec4)ImColor(0.0f, 1.6f, 0.6f));

		if (LAYER_MANAGER.GetActiveLayerIndex() == i)
		{
			ImGui::PushStyleColor(ImGuiCol_Border, (ImVec4)ImColor(0.0f, 1.0f, 0.5f));
		}
		else
		{
			ImGui::PushStyleColor(ImGuiCol_Border, (ImVec4)ImColor(1.0f, 1.6f, 1.6f));
		}

		if (i == -1)
		{
			ImGui::SetCursorPosY(static_cast<float>(YPosition));
			if (ImGui::Button("No Layer"))
			{
				FEUUID ObjectID = ActiveObject->GetID();
				WAIT_MODAL_POPUP.OpenPopup("Switching Layer", "Please wait while the layer is being cleared...", [ObjectID]() {
					AnalysisObject* Object = ANALYSIS_OBJECT_MANAGER.GetAnalysisObjectByID(ObjectID);
					if (Object != nullptr)
						Object->ClearActiveLayer();
				});
			}
		}
		else
		{
			if (ImGui::GetCursorPosX() + GetLayerListButtonSize(ActiveObject->Layers[i]->GetCaption()).x + ButtonSpacing * 2.0f + 4 > (UsableSpaceWidth - 10))
			{
				ImGui::SetCursorPosX(FirstLastButtonPadding * 2.0f);
				CurrentRow++;
			}

			ImGui::SetCursorPosY(static_cast<float>(YPosition + CurrentRow * RowHeight));
			if (ImGui::Button((ActiveObject->Layers[i]->GetCaption() + "##" + std::to_string(i)).c_str()))
			{
				FEUUID ObjectID = ActiveObject->GetID();
				FEUUID LayerID = ActiveObject->Layers[i]->GetID();
				WAIT_MODAL_POPUP.OpenPopup("Switching Layer", "Please wait while the layer is being applied...", [ObjectID, LayerID]() {
					AnalysisObject* Object = ANALYSIS_OBJECT_MANAGER.GetAnalysisObjectByID(ObjectID);
					if (Object != nullptr)
						Object->SetActiveLayer(LayerID);
				});
			}
		}
		
		ImGui::PopStyleColor(4);
	}

	RowCount = CurrentRow + 1;

	ImGui::PopStyleVar(3);
	ImGui::End();

	LayerListWindowPosition.x += CurrentWindowW / 2.0f - 48 / 2.0f;
	LayerListWindowPosition.y += CurrentWindowH;
	ImGui::SetNextWindowPos(LayerListWindowPosition);
	ImGui::SetNextWindowSize(ImVec2(48, 48));
	if (ImGui::Begin("AddNewLayerIconWindow", nullptr, ImGuiWindowFlags_NoMove |
													   ImGuiWindowFlags_NoResize |
													   ImGuiWindowFlags_NoCollapse |
													   ImGuiWindowFlags_NoScrollbar |
													   ImGuiWindowFlags_NoTitleBar |
	                                                   ImGuiWindowFlags_NoBackground))
	{

		ImVec4 Transparent = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
		ImGui::PushStyleColor(ImGuiCol_Button, Transparent);
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
		if (ImGui::ImageButton("AddNewLayerButton", AddNewLayerIcon->GetTextureID(), ImVec2(32, 32), ImVec2(0, 0), ImVec2(1, 1)))
		{
			NEW_LAYER_WINDOW.Show();
		}
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();

		if (ImGui::IsItemHovered())
		{
			ImGui::BeginTooltip();
			ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);
			ImGui::TextUnformatted("Add new layer");
			ImGui::PopTextWrapPos();
			ImGui::EndTooltip();
		}
	}
	ImGui::End();
}

void UIManager::UpdateHistogramData(DataLayer* FromLayer, int NewBinCount)
{
	AnalysisObject* ParentObject = FromLayer->GetMainParentObject();
	if (ParentObject == nullptr || FromLayer->GetInterpolationData() != nullptr || FromLayer->ElementsToData.empty())
		return;

	if (ParentObject->GetType() == DATA_SOURCE_TYPE::MESH)
	{
		MeshAnalysisData* ParentMeshAnalysisData = ParentObject->GetMeshAnalysisData();
		if (ParentMeshAnalysisData == nullptr || ParentMeshAnalysisData->TrianglesArea.size() != FromLayer->ElementsToData.size())
			return;

		Histogram.FillDataBins(FromLayer->ElementsToData, ParentMeshAnalysisData->TrianglesArea, NewBinCount);
	}
	else
	{
		Histogram.FillDataBins(FromLayer->ElementsToData, {}, NewBinCount);
	}

	ANNOTATION_MANAGER.UpdateHistogramWithAnnotationData();
}

void UIManager::RenderHistogramWindow()
{
	bool bLayerWithOneValue = false;
	if (IsActiveObjectAndLayerValid())
	{
		if (LAYER_MANAGER.GetActiveLayer()->GetMin() == LAYER_MANAGER.GetActiveLayer()->GetMax())
			bLayerWithOneValue = true;
	}

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	DataLayer* ActiveLayer = LAYER_MANAGER.GetActiveLayer();
	if (ActiveLayer == nullptr || ActiveLayer->GetType() == LAYER_TYPE::INTERPOLATION)
		return;

	FEMesh* ActiveMesh = static_cast<FEMesh*>(ActiveObject->GetEngineResource());

	static float LastWindowW = 0.0f;
	static float LastWindowH = 0.0f;
	static float Epsilon = 0.001f;

	const ImGuiWindow* HistogramWindow = ImGui::FindWindowByName("Histogram");
	// Graph can not be drawn with less than two bins.
	const int MinBinCount = 2;
	const int PixelBinCount = HistogramWindow != nullptr ? std::max(static_cast<int>(HistogramWindow->SizeFull.x - 20), MinBinCount) : 128;
	if (HistogramWindow != nullptr)
	{
		if (std::abs(LastWindowW - HistogramWindow->SizeFull.x) > Epsilon || std::abs(LastWindowH - HistogramWindow->SizeFull.y) > Epsilon)
		{
			Histogram.SetSize(ImVec2(HistogramWindow->SizeFull.x - 40, HistogramWindow->SizeFull.y - Histogram.GetPosition().y - 50.0f));

			HistogramSelectRegionMin.SetAvailableRange(Histogram.GetSize().x - 1);
			HistogramSelectRegionMax.SetAvailableRange(Histogram.GetSize().x - 1);

			HistogramSelectRegionMin.SetPixelPosition(ImVec2(Histogram.GetSize().x * HistogramSelectRegionMin.GetRangePosition(), 0.0f));
			HistogramSelectRegionMax.SetPixelPosition(ImVec2(Histogram.GetSize().x * HistogramSelectRegionMax.GetRangePosition(), 0.0f));

			if (ActiveMesh != nullptr &&
				bHistogramPixelBins &&
				LAYER_MANAGER.GetActiveLayerIndex() != -1)
			{
				UpdateHistogramData(LAYER_MANAGER.GetActiveLayer(), PixelBinCount);
			}

			LastWindowW = HistogramWindow->SizeFull.x;
			LastWindowH = HistogramWindow->SizeFull.y;
		}
	}

	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

	if (ImGui::Begin("Histogram", nullptr))
	{
		if (!IsActiveObjectAndLayerValid() || bLayerWithOneValue)
			ImGui::BeginDisabled();
		
		ImGui::SetCursorPos(ImVec2(12.0f, 30.0f));
		if (ImGui::Checkbox("Select region mode", &bHistogramSelectRegionMode))
		{
			if (ActiveMesh != nullptr && LAYER_MANAGER.GetActiveLayerIndex() != -1)
			{
				Histogram.SetPosition(ImVec2(Histogram.GetPosition().x, bHistogramSelectRegionMode ? 80.0f : 60.0f));
				Histogram.SetSize(ImVec2(HistogramWindow->SizeFull.x - 40, HistogramWindow->SizeFull.y - Histogram.GetPosition().y - 50.0f));

				if (bHistogramSelectRegionMode)
				{
					HistogramSelectRegionMin.SetStartPosition(Histogram.GetPosition());
					HistogramSelectRegionMin.SetAvailableRange(Histogram.GetSize().x - 1);

					HistogramSelectRegionMax.SetStartPosition(Histogram.GetPosition() + ImVec2(1.0f, 0.0f));
					HistogramSelectRegionMax.SetAvailableRange(Histogram.GetSize().x - 1);
					HistogramSelectRegionMax.SetRangePosition(1.0f);
					HistogramSelectRegionMax.SetPixelPosition(ImVec2(Histogram.GetSize().x, 0.0f));
				}
				else
				{
					HistogramSelectRegionMin.SetRangePosition(0.0f);
					HistogramSelectRegionMin.SetPixelPosition(ImVec2(Histogram.GetSize().x * HistogramSelectRegionMin.GetRangePosition(), 0.0f));

					HistogramSelectRegionMax.SetRangePosition(1.0f);
					HistogramSelectRegionMax.SetPixelPosition(ImVec2(Histogram.GetSize().x * HistogramSelectRegionMax.GetRangePosition(), 0.0f));

					LAYER_MANAGER.GetActiveLayer()->SetSelectedRangeMin(0.0f);
					LAYER_MANAGER.GetActiveLayer()->SetSelectedRangeMax(0.0f);
				}
			}
		}

		if (IsActiveObjectAndLayerValid() && !bLayerWithOneValue)
			Histogram.Render();

		if (bHistogramSelectRegionMode && ActiveMesh != nullptr && LAYER_MANAGER.GetActiveLayerIndex() != -1)
		{
			HistogramSelectRegionMin.Render();
			HistogramSelectRegionMax.Render();

			if (HistogramSelectRegionMin.GetRangePosition() + 0.001f >= HistogramSelectRegionMax.GetRangePosition())
			{
				HistogramSelectRegionMin.SetRangePosition(HistogramSelectRegionMax.GetRangePosition() - 0.001f);
				HistogramSelectRegionMin.SetPixelPosition(ImVec2(Histogram.GetSize().x * HistogramSelectRegionMin.GetRangePosition(), 0.0f));
			}

			if (HistogramSelectRegionMax.GetRangePosition() - 0.001f < HistogramSelectRegionMin.GetRangePosition())
			{
				HistogramSelectRegionMax.SetRangePosition(HistogramSelectRegionMax.GetRangePosition() + 0.001f);
				HistogramSelectRegionMax.SetPixelPosition(ImVec2(Histogram.GetSize().x * HistogramSelectRegionMax.GetRangePosition(), 0.0f));
			}

			// Show the percentage selected area/points.
			float MinValueSelected = LAYER_MANAGER.GetActiveLayer()->GetMin() + (LAYER_MANAGER.GetActiveLayer()->GetMax() - LAYER_MANAGER.GetActiveLayer()->GetMin()) * HistogramSelectRegionMin.GetRangePosition();
			float MaxValueSelected = LAYER_MANAGER.GetActiveLayer()->GetMin() + (LAYER_MANAGER.GetActiveLayer()->GetMax() - LAYER_MANAGER.GetActiveLayer()->GetMin()) * HistogramSelectRegionMax.GetRangePosition();

			static FEUUID LastLayerID;
			static float LastMinValueSelected = 0.0f;
			static float LastMaxValueSelected = 0.0f;
			static glm::dvec2 MinValueDistribution;
			static glm::dvec2 MaxValueDistribution;

			const bool bLayerChanged = LastLayerID != ActiveLayer->GetID();
			if (bLayerChanged || LastMinValueSelected != MinValueSelected)
				MinValueDistribution = UI_INSPECTOR.CalculateWeightDistributionAtValue(ActiveLayer, MinValueSelected);

			if (bLayerChanged || LastMaxValueSelected != MaxValueSelected)
				MaxValueDistribution = UI_INSPECTOR.CalculateWeightDistributionAtValue(ActiveLayer, MaxValueSelected);

			LastLayerID = ActiveLayer->GetID();
			LastMinValueSelected = MinValueSelected;
			LastMaxValueSelected = MaxValueSelected;

			AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
			float PercentageOfWeightSelected = 0.0f;
			std::string WeightLabel = "weight";

			if (ActiveObject != nullptr)
			{
				double TotalWeight = 0.0;
				switch (ActiveObject->GetType())
				{
					case DATA_SOURCE_TYPE::MESH:
					{
						MeshAnalysisData* CurrentMeshAnalysisData = ActiveObject->GetMeshAnalysisData();
						if (CurrentMeshAnalysisData != nullptr)
						{
							TotalWeight = CurrentMeshAnalysisData->GetTotalArea();
							WeightLabel = "area";
						}
						break;
					}

					case DATA_SOURCE_TYPE::POINT_CLOUD:
					{
						PointCloudAnalysisData* CurrentPointCloudAnalysisData = ActiveObject->GetPointCloudAnalysisData();
						if (CurrentPointCloudAnalysisData != nullptr)
						{
							TotalWeight = static_cast<double>(CurrentPointCloudAnalysisData->RawPointCloudData.size());
							WeightLabel = "points";
						}
						break;
					}
				}

				if (TotalWeight > 0.0)
				{
					double PercentageAtMax = (MaxValueDistribution.x / TotalWeight) * 100.0;
					double PercentageAtMin = (MinValueDistribution.x / TotalWeight) * 100.0;
					PercentageOfWeightSelected = static_cast<float>(PercentageAtMax - PercentageAtMin);
				}
			}

			ImGui::SetCursorPos(ImVec2(200.0f, 33.0f));
			std::string CurrentText = "Selected " + WeightLabel + ": " + UI_CORE.TruncateAfterDot(std::to_string(PercentageOfWeightSelected), 3) + " %%";
			ImGui::Text(CurrentText.c_str());
			// Show the percentage selected area/points END.

			// Render text that corresponds to the min value
			ImGui::SetCursorPos(Histogram.GetPosition() + HistogramSelectRegionMin.GetPixelPosition() - ImVec2(HistogramSelectRegionMin.GetSize() * 0.90f, HistogramSelectRegionMin.GetSize() * 1.65f));
			std::string MinValue = UI_CORE.TruncateAfterDot(std::to_string(MinValueSelected), 2);
			ImGui::Text(MinValue.c_str());

			// Line that corresponds to the min value
			ImVec2 ArrowPosition = HistogramWindow->Pos + Histogram.GetPosition() + HistogramSelectRegionMin.GetPixelPosition();
			ImGui::GetWindowDrawList()->AddRectFilled(ArrowPosition - ImVec2(1.0f, 0.0f),
													  ArrowPosition + ImVec2(1.0f, Histogram.GetSize().y - 1.0f),
													  ImColor(56.0f / 255.0f, 205.0f / 255.0f, 137.0f / 255.0f, 165.0f / 255.0f));

			// Render text that corresponds to the min value
			ImGui::SetCursorPos(Histogram.GetPosition() + HistogramSelectRegionMax.GetPixelPosition() - ImVec2(HistogramSelectRegionMax.GetSize() * 0.90f, HistogramSelectRegionMax.GetSize() * 1.65f));
			std::string MaxValue = UI_CORE.TruncateAfterDot(std::to_string(MaxValueSelected), 2);
			ImGui::Text(MaxValue.c_str());

			// Line that corresponds to the max value
			ArrowPosition = HistogramWindow->Pos + Histogram.GetPosition() + HistogramSelectRegionMax.GetPixelPosition();
			ImGui::GetWindowDrawList()->AddRectFilled(ArrowPosition - ImVec2(1.0f, 0.0f),
													  ArrowPosition + ImVec2(1.0f, Histogram.GetSize().y - 1.0f),
													  ImColor(156.0f / 255.0f, 105.0f / 255.0f, 137.0f / 255.0f, 165.0f / 255.0f));
			
			DataLayer* CurrentLayer = LAYER_MANAGER.GetActiveLayer();
			if (CurrentLayer != nullptr)
			{
				CurrentLayer->SetSelectedRangeMin(HistogramSelectRegionMin.GetRangePosition());
				CurrentLayer->SetSelectedRangeMax(HistogramSelectRegionMax.GetRangePosition());
			}
		}

		if (HistogramWindow != nullptr)
			ImGui::SetCursorPos(ImVec2(10.0f, Histogram.GetPosition().y + Histogram.GetSize().y + 20.0f));
		
		if (HistogramWindow != nullptr)
			ImGui::SetCursorPos(ImVec2(130.0f, Histogram.GetPosition().y + Histogram.GetSize().y + 20.0f));
		if (ImGui::Checkbox("BinCount = Pixels", &bHistogramPixelBins))
		{
			UpdateHistogramData(LAYER_MANAGER.GetActiveLayer(), bHistogramPixelBins ? PixelBinCount : 128);
		}

		static char CurrentBinCountChar[1024] = "128";
		if (!bHistogramPixelBins)
		{
			ImGui::SetCursorPosX(290.0f);
			if (HistogramWindow != nullptr)
				ImGui::SetCursorPosY(Histogram.GetPosition().y + Histogram.GetSize().y + 20.0f);
			ImGui::SetNextItemWidth(62);
			if (ImGui::InputText("##BinCount", CurrentBinCountChar, IM_ARRAYSIZE(CurrentBinCountChar), ImGuiInputTextFlags_EnterReturnsTrue) ||
				ImGui::IsMouseClicked(0) && !ImGui::IsItemHovered() || ImGui::GetFocusID() != ImGui::GetID("##BinCount"))
			{
				const int NewBinCount = std::clamp(atoi(CurrentBinCountChar), MinBinCount, PixelBinCount);
				if (Histogram.GetBinCount() != NewBinCount)
				{
					if (ActiveMesh != nullptr && LAYER_MANAGER.GetActiveLayerIndex() != -1)
						UpdateHistogramData(LAYER_MANAGER.GetActiveLayer(), NewBinCount);
				}
			}
		}

		if (!IsActiveObjectAndLayerValid() || bLayerWithOneValue)
			ImGui::EndDisabled();
	}

	ImGui::End();
	ImGui::PopStyleVar();
	ImGui::PopStyleVar();
}

bool UIManager::GetOutputSelectionToFile()
{
	return bOutputSelectionToFile;
}

void UIManager::SetOutputSelectionToFile(const bool NewValue)
{
	bOutputSelectionToFile = NewValue;
}

void UIManager::ShowAboutDialog()
{
	bShouldOpenAboutWindow = true;
}

void UIManager::RenderAboutWindow()
{
	if (bShouldOpenAboutWindow)
	{
		ImGui::OpenPopup("About");
		bShouldOpenAboutWindow = false;
	}

	

	ImGui::SetNextWindowSizeConstraints(ImVec2(400.0f, 0.0f), ImVec2(FLT_MAX, FLT_MAX));
	if (ImGui::BeginPopupModal("About", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
	{
		int WindowW = 0;
		int WindowH = 0;
		APPLICATION.GetMainWindow()->GetSize(&WindowW, &WindowH);

		ImGui::SetWindowPos(ImVec2(WindowW / 2.0f - ImGui::GetWindowWidth() / 2.0f, WindowH / 2.0f - ImGui::GetWindowHeight() / 2.0f));

		float ContentW = ImGui::GetWindowContentRegionMax().x - ImGui::GetWindowContentRegionMin().x;
		auto CenteredText = [ContentW](const std::string& Text) {
			ImVec2 TextSize = ImGui::CalcTextSize(Text.c_str());
			ImGui::SetCursorPosX((ContentW - TextSize.x) / 2.0f + ImGui::GetWindowContentRegionMin().x);
			ImGui::Text("%s", Text.c_str());
		};
		CenteredText(UI_CORE.GetFullVersion());

		ImGui::Separator();
		ImGui::Text("Modules:");

		CenteredText(APPLICATION.GetFullVersion());
		CenteredText(ENGINE.GetFullVersion());
		CenteredText(OBJECT_VIEWER_WINDOW.SceneGraphUI->GetFullVersion());

		ImGui::Separator();

		CenteredText("To submit a bug report or provide feedback,");
		CenteredText("please email me at kberegovyi@ccom.unh.edu.");
		CenteredText("University of New Hampshire CCOM");

		ImGui::Separator();

		float ButtonW = 210.0f;
		ImGui::SetCursorPosX((ContentW - ButtonW) / 2.0f + ImGui::GetWindowContentRegionMin().x);
		if (ImGui::Button("Close", ImVec2(ButtonW, 25.0f)))
			ImGui::CloseCurrentPopup();

		ImGui::EndPopup();
	}
}

void UIManager::ShowMessage(const std::string& Title, const std::string& Message)
{
	MessageTitle = Title;
	MessageText = Message;
	bMessageWindowActive = true;
}

void UIManager::RenderMessageWindow()
{
	if (bMessageWindowActive && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
		ImGui::OpenPopup(MessageTitle.c_str());

	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal(MessageTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
		return;

	ImGui::PushTextWrapPos(600.0f);
	ImGui::TextUnformatted(MessageText.c_str());
	ImGui::PopTextWrapPos();
	ImGui::Separator();

	const float ButtonWidth = 210.0f;
	ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ButtonWidth) / 2.0f);
	if (ImGui::Button("Close", ImVec2(ButtonWidth, 25.0f)))
	{
		bMessageWindowActive = false;
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void UIManager::OnAnnotationColorChanged(AnnotationData* ChangedAnnotationData, int AnnotationID)
{
	if (ChangedAnnotationData == nullptr)
		return;

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr || ChangedAnnotationData->GetAnalysisObject() != ActiveObject)
		return;

	AnnotationInfo* ChangedAnnotationInfo = ChangedAnnotationData->GetAnnotationInfoByID(AnnotationID);
	if (ChangedAnnotationInfo == nullptr || ChangedAnnotationInfo->StackGraphIndex == -1)
		return;

	FEGraphStackInfo* StackInfo = UI.Histogram.GetGraphPointer()->GetStackInfoByID(ChangedAnnotationInfo->StackGraphIndex);
	if (StackInfo == nullptr)
		return;

	glm::vec4 Color = ChangedAnnotationInfo->GetColor();
	StackInfo->StartGradientColor = ImColor(Color.x, Color.y, Color.z);
	StackInfo->EndGradientColor = ImColor(Color.x, Color.y, Color.z);
	UI.Histogram.GetGraphPointer()->InvalidateCache();
}

void UIManager::OnLayerChange()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return;

	LAYER_RASTERIZATION_MANAGER.ClearAllData();

	UI.bHistogramSelectRegionMode = false;
	UI.Histogram.Clear();
	UI.HeatMapColorRange.Clear();

	DEVELOPER_MODE.ClearDebugGrid();

	DataLayer* ActiveLayer = LAYER_MANAGER.GetActiveLayer();
	if (ActiveLayer == nullptr)
		return;

	LAYER_MANAGER.GetActiveLayer()->SetSelectedRangeMin(0.0f);
	LAYER_MANAGER.GetActiveLayer()->SetSelectedRangeMax(0.0f);

	MeshAnalysisData* CurrentMeshAnalysisData = ActiveObject->GetMeshAnalysisData();
	if (ActiveLayer->GetMin() != ActiveLayer->GetMax())
	{
		UI.UpdateHistogramData(ActiveLayer, UI.Histogram.GetBinCount());

		if (CurrentMeshAnalysisData != nullptr)
			CurrentMeshAnalysisData->SetHeatMapType(5);

		UI.HeatMapColorRange.SetColorRangeFunction(GetTurboColorMap);
		UI.HeatMapColorRange.bRenderSlider = true;

		float MiddleOfRange = ActiveLayer->GetMin() + (ActiveLayer->GetMax() - ActiveLayer->GetMin()) / 2.0f;
		UI.HeatMapColorRange.SetSliderValue(MiddleOfRange / ActiveLayer->GetMax());

		if (ActiveLayer->GetType() == LAYER_TYPE::COMPARE)
		{
			UI.HeatMapColorRange.SetColorRangeFunction(CompareColormapValue);
			if (CurrentMeshAnalysisData != nullptr)
				CurrentMeshAnalysisData->SetHeatMapType(6);

			UI.HeatMapColorRange.bRenderSlider = false;
			UI.HeatMapColorRange.SetSliderValue(1.0f);
		}
	}
	else
	{
		if (CurrentMeshAnalysisData != nullptr)
			CurrentMeshAnalysisData->SetHeatMapType(-1);
	}
}

bool UIManager::IsActiveObjectAndLayerValid()
{
	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject == nullptr)
		return false;

	if (ActiveObject->GetActiveLayer() == nullptr)
		return false;

	return true;
}

void UIManager::UpdateProgressModalPopupCurrentValue()
{
	if (bJitterCalculationsInProgress)
	{
		ProgressModalPopupCurrentValue = JITTER_MANAGER.GetProgress();
	}
	else if (bLayerRasterizationCalculationsInProgress)
	{
		ProgressModalPopupCurrentValue = LAYER_RASTERIZATION_MANAGER.GetProgress();
	}
}

void UIManager::OnLayerRasterizationCalculationsStart()
{
	UI.bLayerRasterizationCalculationsInProgress = true;
	UI.bShouldCloseProgressPopup = false;
	UI.bShouldOpenProgressPopup = true;
}

void UIManager::OnLayerRasterizationCalculationsEnd()
{
	UI.bShouldCloseProgressPopup = true;
	UI.bLayerRasterizationCalculationsInProgress = false;
}

bool UIManager::IsProgressModalPopupOpen()
{
	return !bShouldCloseProgressPopup;
}

FEWeightedHistogram* UIManager::GetHistogramPointer()
{
	return &Histogram;
}