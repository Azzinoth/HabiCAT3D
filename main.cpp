#include "SubSystems/ConsoleJobs/ConsoleJobManager.h"
#include "SubSystems/VRManager/VRManager.h"
#include "SubSystems/VolumetricReconstruction/VolumetricReconstruction.h"
#include "SubSystems/UpdateManager.h"
#include "Tests/RunAllTests.h"
#ifdef HABICAT_MCP_SUPPORT
#include "SubSystems/MCPToolManager.h"
#endif
using namespace FocalEngine;

glm::vec4 ClearColor = glm::vec4(0.33f, 0.39f, 0.49f, 1.0f);

void LoadResource(std::string FileName);

static void DropCallback(int Count, const char** Paths);
void DropCallback(int Count, const char** Paths)
{
	if (UI.IsProgressModalPopupOpen())
		return;

	std::vector<std::string> FileNames(Paths, Paths + Count);
	WAIT_MODAL_POPUP.OpenPopup("Loading Resource", "Please wait while the resource is being loaded...", [FileNames]() {
		for (const std::string& FileName : FileNames)
			ANALYSIS_OBJECT_MANAGER.LoadResource(FileName);
	});
}

void AfterNewResourceLoads(AnalysisObject* NewObject)
{
	if (NewObject == nullptr)
		return;

	FEEntity* ActiveEntity = ANALYSIS_OBJECT_MANAGER.GetActiveEntity();
	if (ActiveEntity == nullptr)
		return;

	ResourceAnalysisData* AnalysisData = NewObject->GetAnalysisData();

	if (APPLICATION.GetGraphicsMode() != FEGraphicsMode::None)
	{
		ActiveEntity->GetComponent<FETransformComponent>().SetPosition(-AnalysisData->GetAABB().GetCenter());
		AnalysisData->Position->SetPosition(-AnalysisData->GetAABB().GetCenter());
	}

	if (APPLICATION.GetGraphicsMode() != FEGraphicsMode::None)
	{
		if (ANALYSIS_OBJECT_MANAGER.GetAnalysisObjectCount() == 1)
			SETTINGS_WINDOW.SetIsArcBallCamera(true);

		if (NewObject->GetType() == DATA_SOURCE_TYPE::MESH)
			ANALYSIS_OBJECT_MANAGER.CustomMeshShader->UpdateUniformData("lightDirection", glm::normalize(ANALYSIS_OBJECT_MANAGER.GetAllMeshObjectsAverageNormal()));
	}

	AnalysisObject* ActiveObject = ANALYSIS_OBJECT_MANAGER.GetActiveAnalysisObject();
	if (ActiveObject != nullptr &&
		ActiveObject->GetType() == DATA_SOURCE_TYPE::MESH &&
		ActiveObject->Layers.empty())
	{
		DataLayer* NewLayer = HEIGHT_LAYER_PRODUCER.Calculate();
		if (NewLayer != nullptr)
			ActiveObject->AddLayer(NewLayer);
	}
}

void LoadResource(std::string FileName)
{
	WAIT_MODAL_POPUP.OpenPopup("Loading Resource", "Please wait while the resource is being loaded...", [FileName]() {
		ANALYSIS_OBJECT_MANAGER.LoadResource(FileName);
	});
}

void MouseButtonCallback(int Button, int Action, int Mods)
{
	if (SCENE_WINDOW.IsMouseCapturedByUI())
	{
		MAIN_SCENE_MANAGER.GetMainCamera()->GetComponent<FECameraComponent>().SetActive(false);
		return;
	}

	if (Button == GLFW_MOUSE_BUTTON_2 && Action == GLFW_PRESS)
	{
		MAIN_SCENE_MANAGER.GetMainCamera()->GetComponent<FECameraComponent>().SetActive(true);
	}
	else if (Button == GLFW_MOUSE_BUTTON_2 && Action == GLFW_RELEASE)
	{
		MAIN_SCENE_MANAGER.GetMainCamera()->GetComponent<FECameraComponent>().SetActive(false);
	}
}

void WindowResizeCallback(int Width, int Height)
{
	SCREENSHOT_MANAGER.RenderTargetWasResized();
}

void AddFontOnSecondFrame()
{
	static bool bFirstTime = true;
	static bool bFontCreated = false;

	if (bFirstTime)
	{
		bFirstTime = false;
	}
	else
	{
		if (!bFontCreated)
		{
			glfwMakeContextCurrent(APPLICATION.GetMainWindow()->GetGlfwWindow());
			ImGui::SetCurrentContext(APPLICATION.GetMainWindow()->GetImGuiContext());

			bFontCreated = true;
			ImGui::GetIO().Fonts->AddFontFromFileTTF("Resources/Cousine-Regular.ttf", 32);
			ImGui::GetIO().Fonts->Build();
		}
	}
}

void ConsoleMainFunction()
{
	// Wait until the console window is created
	bool Success = APPLICATION.HasConsoleWindow();
	while (!Success)
	{
		Success = APPLICATION.HasConsoleWindow();
	}

	// To ensure initialisation of JITTER_MANAGER
	JITTER_MANAGER.GetInstance();

	while (true)
	{
		CONSOLE_JOB_MANAGER.Update();
		if (!CONSOLE_JOB_MANAGER.HasJobs())
			std::this_thread::sleep_for(std::chrono::milliseconds(10));

		if (!APPLICATION.IsNotTerminated())
			break;
	}
}

void ConsoleThreadCode(void* InputData)
{
	// To keep console window open
	while (APPLICATION.IsNotTerminated())
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
}

void ApplyHeadLight()
{
	FEEntity* CameraEntity = MAIN_SCENE_MANAGER.GetMainCamera();
	if (CameraEntity != nullptr && CameraEntity->HasComponent<FECameraComponent>() && ANALYSIS_OBJECT_MANAGER.CustomMeshShader != nullptr)
	{
		const glm::mat4 ViewMatrix = CameraEntity->GetComponent<FECameraComponent>().GetViewMatrix();
		const glm::vec3 CameraRight = glm::vec3(ViewMatrix[0][0], ViewMatrix[1][0], ViewMatrix[2][0]);
		const glm::vec3 CameraUp = glm::vec3(ViewMatrix[0][1], ViewMatrix[1][1], ViewMatrix[2][1]);
		const glm::vec3 CameraForward = -glm::vec3(ViewMatrix[0][2], ViewMatrix[1][2], ViewMatrix[2][2]);

		const glm::vec3 LightDirection = glm::normalize(-CameraForward + 0.4f * CameraUp - 0.2f * CameraRight);
		ANALYSIS_OBJECT_MANAGER.CustomMeshShader->UpdateUniformData("lightDirection", LightDirection);
	}
}

void MainWindowRender()
{
	ApplyHeadLight();

	if (UI_INSPECTOR.ShouldTakeScreenshot())
	{
		ClearColor.w = UI_INSPECTOR.ShouldUseTransparentBackground() ? 0.0f : 1.0f;
		glClearColor(ClearColor.x, ClearColor.y, ClearColor.z, ClearColor.w);

		UI_INSPECTOR.SetShouldTakeScreenshot(false);
		SCREENSHOT_MANAGER.TakeScreenshot();
		return;
	}

	UI.SetUpDocking();

	VOLUMETRIC_RECONSTRUCTION.RenderUI();

	UI.Render();
}

// Images from different machines should be comparable, so window should not depend on user's layout, screen or input.
void SetUpWindowForGUITest(int Width, int Height)
{
	ImGui::GetIO().IniFilename = nullptr;

	// ImGuiConfigFlags_NoMouse is not enough, some parts of UI use cursor position directly.
	ImGuiContextHook IgnoreInputHook;
	IgnoreInputHook.Type = ImGuiContextHookType_NewFramePre;
	IgnoreInputHook.Callback = [](ImGuiContext* Context, ImGuiContextHook* Hook) { ImGui::GetIO().ClearEventsQueue(); };
	ImGui::AddContextHook(ImGui::GetCurrentContext(), &IgnoreInputHook);

	// Windows shrinks a window with a title bar if it does not fit on the screen.
	GLFWwindow* Window = APPLICATION.GetMainWindow()->GetGlfwWindow();
	glfwSetWindowAttrib(Window, GLFW_DECORATED, GLFW_FALSE);
	glfwSetWindowPos(Window, 0, 0);
	glfwSetWindowSize(Window, Width, Height);
}

GLFWimage ConvertIconToGLFWImage(HICON Icon)
{
	ICONINFO IconInfo;
	GetIconInfo(Icon, &IconInfo);
	BITMAP BMP;
	GetObject(IconInfo.hbmColor, sizeof(BITMAP), &BMP);

	GLFWimage Result;
	Result.width = BMP.bmWidth;
	Result.height = BMP.bmHeight;

	int BytesPerPixel = BMP.bmBitsPixel / 8;
	int Size = Result.width * Result.height * 4;
	Result.pixels = new unsigned char[Size];

	// Get the bits from the bitmap and store them in the GLFWimage
	GetBitmapBits(IconInfo.hbmColor, Size, Result.pixels);

	// Convert BGR to RGB
	for (int i = 0; i < Size; i += 4)
		std::swap(Result.pixels[i], Result.pixels[i + 2]); // Swap B and R
	
	// Clean up
	DeleteObject(IconInfo.hbmColor);
	DeleteObject(IconInfo.hbmMask);

	return Result;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
	//LOG.SetFileOutput(true);

	// Without it Windows ignores requested timer resolution when all windows of the app are minimized or covered, and calculations become slower.
	PROCESS_POWER_THROTTLING_STATE PowerThrottlingState = {};
	PowerThrottlingState.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
	PowerThrottlingState.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
	SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &PowerThrottlingState, sizeof(PowerThrottlingState));

	const auto ProcessorCount = THREAD_POOL.GetLogicalCoreCount();
	const unsigned int HowManyToUse = ProcessorCount > 4 ? ProcessorCount - 2 : 1;

	THREAD_POOL.SetConcurrentThreadCount(HowManyToUse);

	bool bIsConsoleModeRequested = false;
	bool bIsGUITestModeRequested = false;
	std::vector<CommandLineAction> ParsedCommandActions;

	ParsedCommandActions = APPLICATION.ParseCommandLine(lpCmdLine);
	if (!ParsedCommandActions.empty())
		std::transform(ParsedCommandActions[0].Action.begin(), ParsedCommandActions[0].Action.end(), ParsedCommandActions[0].Action.begin(), [](unsigned char c) { return std::tolower(c); });

	if (!ParsedCommandActions.empty() && ParsedCommandActions[0].Action == "console")
	{
		bIsConsoleModeRequested = true;
		ParsedCommandActions.erase(ParsedCommandActions.begin());
	}
	else if (!ParsedCommandActions.empty() && ParsedCommandActions[0].Action == "gui_test")
	{
		bIsGUITestModeRequested = true;
		ParsedCommandActions.erase(ParsedCommandActions.begin());
	}

	if (bIsConsoleModeRequested)
	{
		FEConsoleWindow* Console = APPLICATION.CreateConsoleWindow(ConsoleThreadCode);
		Console->WaitForCreation();
		Console->SetTitle("HabiCAT3D console");

		ENGINE.InitHeadless();
		ANNOTATION_MANAGER.Initialize();

		bool bRunTestsRequested = false;
		if (!ParsedCommandActions.empty())
		{
			std::string FirstAction = ParsedCommandActions[0].Action;
			std::transform(FirstAction.begin(), FirstAction.end(), FirstAction.begin(), [](unsigned char c) { return std::tolower(c); });
			if (FirstAction == "run_tests")
			{
				bRunTestsRequested = true;
				ParsedCommandActions.erase(ParsedCommandActions.begin());
			}
		}

		if (bRunTestsRequested)
		{
			testing::GTEST_FLAG(output) = "xml:HabiCAT3D_Tests.xml";
			int FakeArgc = 1;
			char FakeArgv0[] = "HabiCAT3D";
			char* FakeArgv[] = { FakeArgv0, nullptr };
			testing::InitGoogleTest(&FakeArgc, FakeArgv);

			std::cout << "Running HabiCAT3D test suite..." << std::endl;
			int TestResult = RUN_ALL_TESTS();
			std::cout << std::endl << "Test suite finished with exit code " << TestResult << "." << std::endl;
			std::cout << "Close the console window to exit." << std::endl;

			while (ENGINE.IsNotTerminated())
			{
				ENGINE.BeginFrame();
				APPLICATION.RenderWindows();
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
				ENGINE.Render();
				ENGINE.EndFrame();
			}

			return TestResult;
		}

		std::vector<ConsoleJob*> ParsedJobs = CONSOLE_JOB_MANAGER.ConvertCommandAction(ParsedCommandActions);
		for (size_t i = 0; i < ParsedJobs.size(); i++)
		{
			CONSOLE_JOB_MANAGER.AddJob(ParsedJobs[i]);
		}

		while (ENGINE.IsNotTerminated())
		{
			ENGINE.BeginFrame();

			ConsoleMainFunction();
			APPLICATION.RenderWindows();
			std::this_thread::sleep_for(std::chrono::milliseconds(100));

			ENGINE.Render();
			ENGINE.EndFrame();
		}
	}
	else
	{
		const int WindowWidth = bIsGUITestModeRequested ? 1920 : 1280;
		const int WindowHeight = bIsGUITestModeRequested ? 1080 : 720;
		ENGINE.InitWindow(WindowWidth, WindowHeight, "HabiCAT3D");
		// If I will directly assign result of APPLICATION.AddWindow to UI.MainWindow, then in Release build with full optimization app will crash, because of execution order.
		FEWindow* MainWindow = APPLICATION.GetMainWindow();
		ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
		ImGui::GetIO().ConfigWindowsMoveFromTitleBarOnly = true;
		if (bIsGUITestModeRequested)
			SetUpWindowForGUITest(WindowWidth, WindowHeight);

		GLFWimage Icon = ConvertIconToGLFWImage(LoadIcon(hInstance, MAKEINTRESOURCE(101)));
		glfwSetWindowIcon(MainWindow->GetGlfwWindow(), 1, &Icon);

		APPLICATION.GetMainWindow()->SetRenderFunction(MainWindowRender);
		APPLICATION.GetMainWindow()->AddOnDropCallback(DropCallback);
		if (!bIsGUITestModeRequested)
			APPLICATION.GetMainWindow()->AddOnMouseButtonCallback(MouseButtonCallback);
		APPLICATION.GetMainWindow()->AddOnResizeCallback(WindowResizeCallback);

		FEEntity* CameraEntity = MAIN_SCENE_MANAGER.GetMainCamera();
		CAMERA_SYSTEM.SetCameraRenderingPipeline(CameraEntity, FERenderingPipeline::Forward_Simplified);
		FECameraComponent& CameraComponent = CameraEntity->GetComponent<FECameraComponent>();
		CameraComponent.SetClearColor(glm::vec4(ClearColor.x, ClearColor.y, ClearColor.z, ClearColor.w));
		CameraComponent.SetNearPlane(0.1f);
		CameraComponent.SetActive(false);

		ANALYSIS_OBJECT_MANAGER.AddOnObjectLoadCallback(AfterNewResourceLoads);

		SCREENSHOT_MANAGER.Init();
		DEVELOPER_MODE.Initialize();
		ANNOTATION_MANAGER.Initialize();
		if (!bIsGUITestModeRequested)
			UPDATE_MANAGER.CheckAsync();
#ifdef HABICAT_MCP_SUPPORT
		MCP_TOOL_MANAGER.Initialize();
#endif

		if (bIsGUITestModeRequested)
		{
			std::vector<ConsoleJob*> ParsedJobs = CONSOLE_JOB_MANAGER.ConvertCommandAction(ParsedCommandActions);
			for (size_t i = 0; i < ParsedJobs.size(); i++)
				CONSOLE_JOB_MANAGER.AddJob(ParsedJobs[i]);
		}

		// Fonts and docking are set up in the first frames.
		int FramesBeforeFirstJob = 10;

		while (ENGINE.IsNotTerminated())
		{
			AddFontOnSecondFrame();

			ENGINE.BeginFrame();
			ENGINE.Render();
			ENGINE.EndFrame();

			// Each jitter has several steps, without it every step would wait for the next frame.
			const uint64_t FrameEndTime = TIME.GetTimeStamp(FE_TIME_RESOLUTION_MILLISECONDS);
			while (JITTER_MANAGER.GetJitterDoneCount() != JITTER_MANAGER.GetJitterToDoCount() &&
				   TIME.GetTimeStamp(FE_TIME_RESOLUTION_MILLISECONDS) - FrameEndTime < 20)
			{
				if (!JITTER_MANAGER.Update())
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}

			if (!bIsGUITestModeRequested || !ENGINE.IsNotTerminated())
				continue;

			if (FramesBeforeFirstJob > 0)
			{
				FramesBeforeFirstJob--;
				continue;
			}

			const bool bAllJobsAreDone = !CONSOLE_JOB_MANAGER.HasJobs();
			CONSOLE_JOB_MANAGER.Update();
			if (bAllJobsAreDone)
				APPLICATION.Close();
		}
	}

	return 0;
}