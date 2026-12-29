#include "UIWaitModalPopup.h"
#include "imgui_internal.h"
using namespace FocalEngine;

WaitModalPopup::WaitModalPopup() {}
WaitModalPopup::~WaitModalPopup() {}

void WaitModalPopup::OpenPopup(const std::string& Title, const std::string& Message, std::function<void()> AfterPopupWasRendered)
{
	CurrentPopupData.Title = Title;
	CurrentPopupData.Message = Message;
	CurrentPopupData.AfterPopupWasRendered = AfterPopupWasRendered;

	bActive = true;
	PresentedFrames = 0;
}

void WaitModalPopup::Render()
{
	if (bActive && !ImGui::IsPopupOpen(CurrentPopupData.Title.c_str()))
		ImGui::OpenPopup(CurrentPopupData.Title.c_str());

	int TitleWidth = static_cast<int>(ImGui::CalcTextSize(CurrentPopupData.Title.c_str()).x + 40);
	int MessageWidth = static_cast<int>(ImGui::CalcTextSize(CurrentPopupData.Message.c_str()).x + 40);

	int PopupWidth = TitleWidth > MessageWidth ? TitleWidth : MessageWidth;
	ImGui::SetNextWindowSize(ImVec2(static_cast<float>(PopupWidth), 0.0f));
	if (!ImGui::BeginPopupModal(CurrentPopupData.Title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	int MainWindowWidth = 0;
	int MainWindowHeight = 0;
	APPLICATION.GetMainWindow()->GetSize(&MainWindowWidth, &MainWindowHeight);
	ImGui::SetWindowPos(ImVec2(MainWindowWidth / 2.0f - ImGui::GetWindowWidth() / 2.0f, MainWindowHeight / 2.0f - ImGui::GetWindowHeight() / 2.0f));

	float TextWidth = ImGui::CalcTextSize(CurrentPopupData.Message.c_str()).x;
	ImGui::SetCursorPosX((ImGui::GetWindowWidth() - TextWidth) / 2.0f);
	ImGui::TextUnformatted(CurrentPopupData.Message.c_str());

	if (!bActive)
	{
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}

	// ImGui fades the modal background in over several frames, blocking work would stop it in the middle.
	ImGui::GetCurrentContext()->DimBgRatio = 1.0f;

	// ImGui hides a popup on its first frame and centers it only after the second one.
	if (PresentedFrames >= 3)
	{
		const std::function<void()> AfterPopupWasRendered = std::move(CurrentPopupData.AfterPopupWasRendered);
		if (AfterPopupWasRendered != nullptr)
			AfterPopupWasRendered();

		CurrentPopupData.AfterPopupWasRendered = nullptr;
		bActive = false;
		ImGui::CloseCurrentPopup();
	}
	
	PresentedFrames++;
	ImGui::EndPopup();
}