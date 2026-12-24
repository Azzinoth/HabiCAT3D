#include "ScreenshotJob.h"
using namespace FocalEngine;

ScreenshotJob::ScreenshotJob(std::string FilePath)
{
	Type = "SCREENSHOT_JOB";
	this->FilePath = FilePath;
}

ScreenshotJob* ScreenshotJob::CreateInstance(CommandLineAction ActionToParse)
{
	ScreenshotJob* Result = nullptr;

	if (ActionToParse.Settings.find("filepath") == ActionToParse.Settings.end())
		return Result;

	if (ActionToParse.Settings["filepath"].empty())
		return Result;

	Result = new ScreenshotJob(ActionToParse.Settings["filepath"]);

	return Result;
}

ConsoleJobInfo ScreenshotJob::GetInfo()
{
	ConsoleJobInfo Info;
	Info.CommandName = "screenshot";
	Info.Purpose = "Saves an image of the whole application window. Works only in GUI test mode, which is started with '-gui_test' as the first command.";
	ConsoleJobSettingsInfo CurrentSettingInfo;
	CurrentSettingInfo.Name = "filepath";
	CurrentSettingInfo.Description = "The path of the PNG file to save.";
	CurrentSettingInfo.bIsOptional = false;
	Info.SettingsInfo.push_back(CurrentSettingInfo);

	return Info;
}

bool ScreenshotJob::IsAnyPopupVisible()
{
	// Background dimming is still fading out for some time after modal popup was closed.
	const ImGuiContext* CurrentContext = ImGui::GetCurrentContext();
	return CurrentContext->OpenPopupStack.Size > 0 || CurrentContext->DimBgRatio > 0.0f;
}

std::vector<unsigned char> ScreenshotJob::ReadWindowPixels(int& Width, int& Height)
{
	glfwGetFramebufferSize(APPLICATION.GetMainWindow()->GetGlfwWindow(), &Width, &Height);

	const size_t RowSize = static_cast<size_t>(Width) * 4;
	std::vector<unsigned char> BottomUpPixels(RowSize * Height);

	// UI is drawn right before buffers are swapped, so only front buffer contains the whole window.
	FE_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, 0));
	FE_GL_ERROR(glPixelStorei(GL_PACK_ALIGNMENT, 1));
	FE_GL_ERROR(glReadBuffer(GL_FRONT));
	FE_GL_ERROR(glReadPixels(0, 0, Width, Height, GL_RGBA, GL_UNSIGNED_BYTE, BottomUpPixels.data()));
	FE_GL_ERROR(glReadBuffer(GL_BACK));

	std::vector<unsigned char> Pixels(BottomUpPixels.size());
	for (int Row = 0; Row < Height; Row++)
		std::copy_n(BottomUpPixels.begin() + RowSize * (Height - 1 - Row), RowSize, Pixels.begin() + RowSize * Row);

	for (size_t i = 3; i < Pixels.size(); i += 4)
		Pixels[i] = 255;

	return Pixels;
}

bool ScreenshotJob::Execute(void* InputData, void* OutputData)
{
	if (APPLICATION.GetMainWindow() == nullptr)
	{
		std::string ErrorMessage = "Error: Screenshot was not saved - " + FilePath + ". It needs the application window, please use '-gui_test' instead of '-console'.";
		OutputConsoleTextWithColor(ErrorMessage, 255, 0, 0);
		return false;
	}

	const int MaxFramesToWait = 600;
	const int UnchangedFramesNeeded = 10;

	// Popup that was requested by the previous job is opened only in the next frame.
	RenderOneFrame();
	for (int i = 0; i < MaxFramesToWait && IsAnyPopupVisible() && ENGINE.IsNotTerminated(); i++)
		RenderOneFrame();

	int Width = 0;
	int Height = 0;
	int UnchangedFrames = 0;
	std::vector<unsigned char> Pixels;
	for (int i = 0; i < MaxFramesToWait && UnchangedFrames < UnchangedFramesNeeded && ENGINE.IsNotTerminated(); i++)
	{
		RenderOneFrame();
		std::vector<unsigned char> CurrentPixels = ReadWindowPixels(Width, Height);
		UnchangedFrames = CurrentPixels == Pixels ? UnchangedFrames + 1 : 0;
		Pixels = std::move(CurrentPixels);
	}

	if (UnchangedFrames < UnchangedFramesNeeded || IsAnyPopupVisible())
	{
		std::string ErrorMessage = "Error: Screenshot was not saved - " + FilePath + ". Content of the window did not stop changing.";
		OutputConsoleTextWithColor(ErrorMessage, 255, 0, 0);
		return false;
	}

	if (!RESOURCE_MANAGER.ExportRawDataToPNG(FilePath, Pixels.data(), Width, Height, GL_RGBA))
	{
		std::string ErrorMessage = "Error: Screenshot was not saved - " + FilePath + ". Please check the file path and try again.";
		OutputConsoleTextWithColor(ErrorMessage, 255, 0, 0);
		return false;
	}

	OutputConsoleTextWithColor("Screenshot saved: " + FilePath + " (" + std::to_string(Width) + "x" + std::to_string(Height) + ")", 0, 255, 0);
	return true;
}
