cmake_minimum_required(VERSION 3.10)

set(BUILD_TYPE "Debug and Release" CACHE STRING "Choose Build type")
set(CMAKE_BUILD_TYPE Debug)
set(CMAKE_CONFIGURATION_TYPES Debug Release)

# set the project name
project(HabiCAT3D)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_CXX_FLAGS_DEBUG "/MP /Zi /MTd /Od")
set(CMAKE_CXX_FLAGS_RELEASE "/MP /MT /O2")

set(CMAKE_EXE_LINKER_FLAGS_DEBUG "/INCREMENTAL /DEBUG")

# Set the stack reserve size to 10 MB
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /STACK:10485760")

# Because of we are catching CGAL exceptions in the loop, we need to enable this flag
if(MSVC)
    add_compile_options(/bigobj)
endif()

# Turn on the ability to create folders to organize projects (.vcproj)
# It creates "CMakePredefinedTargets" folder by default and adds CMake
# defined projects like INSTALL.vcproj and ZERO_CHECK.vcproj
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Before engine is added, because engine links plugins that are in its Plugins folder at that moment.
include(${CMAKE_CURRENT_SOURCE_DIR}/SubSystems/FocalEngine/SubSystems/PluginSystem/FEPlugins.cmake)
fe_require_plugin(LASPlugin REPOSITORY Azzinoth/LASPlugin VERSION 1.0.4 SHA256 35700773d43c9e7d48cec5495c4c6406eebc401f939f3edfd77d7d7ef22ce61d)
fe_require_plugin(GDALPlugin REPOSITORY Azzinoth/GDALPlugin VERSION 1.0.3 SHA256 c5e89e89f5df306b2c8c920d10462ab30c47a960f2234ad0a562367eac6c6eb4)

option(HABICAT_MCP_SUPPORT "AI assistants could use HabiCAT through MCP server of MCPPlugin" OFF)
if(HABICAT_MCP_SUPPORT)
	fe_require_plugin(PythonPlugin REPOSITORY Azzinoth/PythonPlugin VERSION 1.0.2 SHA256 a3afed10e293b15ad3fbac7ac4aa967f35a350c30e831e8e046806380395f84f)
	fe_require_plugin(MCPPlugin REPOSITORY Azzinoth/MCPPlugin VERSION 1.0.3 SHA256 bf63e3ac55e1a5ee2d4ba36e2d7d87b351d41966229d7ab16f0d59c735c80d88)
endif()

if(NOT TARGET FocalEngine)
	add_subdirectory(SubSystems/FocalEngine)
endif()

set(DEAR_IMGUI_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/SubSystems/FocalEngine/SubSystems/FEBasicApplication/ThirdParty/imgui CACHE PATH "Path to Dear ImGui directory." FORCE)
if(NOT TARGET FESceneGraphUI)
    add_subdirectory(SubSystems/FESceneGraphUI)
endif()

# Extract the relative path of the engine folder
file(RELATIVE_PATH RELATIVE_PATH_TO_ENGINE_FOLDER "${CMAKE_CURRENT_SOURCE_DIR}" "${ENGINE_FOLDER}")
# We need to re-configure the Config.h file for the engine
# This is necessary for any project that will include FocalEngine
# to make sure that the engine can find its dependencies
set(ENGINE_FOLDER "${RELATIVE_PATH_TO_ENGINE_FOLDER}")
configure_file(${ENGINE_FOLDER}/ResourceManager/Config.h.in ${ENGINE_FOLDER}/ResourceManager/Config.h @ONLY)

if(USE_STATIC_RUNTIME)
    # Add standard FocalEngine native scripts
    # TODO: This should be done in the FocalEngine project, or make it simpler to add it user projects
    file(GLOB Unpacked_NativeScript_e1ff1a0e-000b-5f87-9b08-dcec07635c17_SRC
	    "SubSystems/FocalEngine/Resources/UserScriptsData/ExtractedScriptModules/e1ff1a0e-000b-5f87-9b08-dcec07635c17/FirstScript.h"
	    "SubSystems/FocalEngine/Resources/UserScriptsData/ExtractedScriptModules/e1ff1a0e-000b-5f87-9b08-dcec07635c17/FirstScript.cpp"
    )

    file(GLOB HabiCATNativeScripts_ArcBall_SRC
        "SubSystems/ArcBallCameraController.h"
        "SubSystems/ArcBallCameraController.cpp"
    )
endif()

# *************** SUB_SYSTEM ***************

file(GLOB SubSystems_SRC
	"SubSystems/CGALDeclarations.h"
	"SubSystems/AnalysisObjectManager.cpp"
	"SubSystems/AnalysisObjectManager.h"
	"SubSystems/RUGArrays.cpp"
	"SubSystems/RUGArrays.h"
	"SubSystems/SphereVectors.h"
	"SubSystems/LayerRasterizationManager.cpp"
	"SubSystems/LayerRasterizationManager.h"
	"SubSystems/ScreenshotManager.cpp"
	"SubSystems/ScreenshotManager.h"
	"SubSystems/UpdateManager.cpp"
	"SubSystems/UpdateManager.h"
)

if(HABICAT_MCP_SUPPORT)
	list(APPEND SubSystems_SRC
		"SubSystems/MCPToolManager.cpp"
		"SubSystems/MCPToolManager.h"
	)
endif()

file(GLOB SubSystems_Layers_Producers_SRC
	"SubSystems/ComplexityCore/Layers/Producers/HeightLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/HeightLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/AreaLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/AreaLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/TriangleEdgeLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/TriangleEdgeLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/CompareLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/CompareLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/RugosityLayerProducer.cpp" 
	"SubSystems/ComplexityCore/Layers/Producers/RugosityLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/VectorDispersionLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/VectorDispersionLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/FractalDimensionLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/FractalDimensionLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/TriangleCountLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/TriangleCountLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/PointDensityLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/PointDensityLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/StructuralRoughnessLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/StructuralRoughnessLayerProducer.h"
	"SubSystems/ComplexityCore/Layers/Producers/InterpolationLayerProducer.cpp"
	"SubSystems/ComplexityCore/Layers/Producers/InterpolationLayerProducer.h"
)

file(GLOB SubSystems_Layers_SRC
	"SubSystems/ComplexityCore/Layers/DataLayer.cpp"
	"SubSystems/ComplexityCore/Layers/DataLayer.h"
	"SubSystems/ComplexityCore/Layers/LayerManager.cpp"
	"SubSystems/ComplexityCore/Layers/LayerManager.h"
)

file(GLOB SubSystems_ComplexityCore_SRC
	"SubSystems/ComplexityCore/AnalysisData.cpp"
	"SubSystems/ComplexityCore/AnalysisData.h"
	"SubSystems/ComplexityCore/MeasurementGrid.cpp"
	"SubSystems/ComplexityCore/MeasurementGrid.h"
	"SubSystems/ComplexityCore/JitterManager.cpp"
	"SubSystems/ComplexityCore/JitterManager.h"
)

file(GLOB SubSystems_Developer_Mode_SRC
	"SubSystems/DeveloperMode.cpp"
	"SubSystems/DeveloperMode.h"
)

file(GLOB SubSystems_VolumetricReconstruction_SRC
	"SubSystems/VolumetricReconstruction/VolumetricReconstruction.cpp"
	"SubSystems/VolumetricReconstruction/VolumetricReconstruction.h"
	"SubSystems/VolumetricReconstruction/VolumeTransferFunctionWidget.h"
	"SubSystems/VolumetricReconstruction/VolumeTransferFunctionWidget.cpp"
)

file(GLOB SubSystems_UI_SRC
	"SubSystems/UI/UICore.cpp"
	"SubSystems/UI/UICore.h"
	"SubSystems/UI/UIWaitModalPopup.cpp"
	"SubSystems/UI/UIWaitModalPopup.h"
	"SubSystems/UI/UIComponents.cpp"
	"SubSystems/UI/UIComponents.h"
	"SubSystems/UI/UIWeightedHistogram.cpp"
	"SubSystems/UI/UIWeightedHistogram.h"
	"SubSystems/UI/NewLayerWindow.cpp"
	"SubSystems/UI/NewLayerWindow.h"
	"SubSystems/UI/LoadPhotogrammetryWindow.cpp"
	"SubSystems/UI/LoadPhotogrammetryWindow.h"
	"SubSystems/UI/HabiCATGraphBackend.cpp"
	"SubSystems/UI/HabiCATGraphBackend.h"
	"SubSystems/UI/ObjectViewerWindow.cpp"
	"SubSystems/UI/ObjectViewerWindow.h"
	"SubSystems/UI/SceneWindow.cpp"
	"SubSystems/UI/SceneWindow.h"
	"SubSystems/UI/SettingsWindow.cpp"
	"SubSystems/UI/SettingsWindow.h"
	"SubSystems/UI/UIInspector.cpp"
	"SubSystems/UI/UIInspector.h"
	"SubSystems/UI/UIManager.cpp"
	"SubSystems/UI/UIManager.h"
)

file(GLOB SubSystems_ConsoleJobs_SRC
	"SubSystems/ConsoleJobs/ConsoleJob.h"
	"SubSystems/ConsoleJobs/ConsoleJob.cpp"
	"SubSystems/ConsoleJobs/ExitJob.h"
	"SubSystems/ConsoleJobs/ExitJob.cpp"
	"SubSystems/ConsoleJobs/HelpJob.h"
	"SubSystems/ConsoleJobs/HelpJob.cpp"
	"SubSystems/ConsoleJobs/FileLoadJob.h"
	"SubSystems/ConsoleJobs/FileLoadJob.cpp"
	"SubSystems/ConsoleJobs/FileSaveJob.h"
	"SubSystems/ConsoleJobs/FileSaveJob.cpp"
	"SubSystems/ConsoleJobs/ComplexityJob.h"
	"SubSystems/ConsoleJobs/ComplexityJob.cpp"
	"SubSystems/ConsoleJobs/EvaluationJob.h"
	"SubSystems/ConsoleJobs/EvaluationJob.cpp"
	"SubSystems/ConsoleJobs/GlobalSettingJob.h"
	"SubSystems/ConsoleJobs/GlobalSettingJob.cpp"
	"SubSystems/ConsoleJobs/ExportLayerAsImageJob.h"
	"SubSystems/ConsoleJobs/ExportLayerAsImageJob.cpp"
	"SubSystems/ConsoleJobs/QueryJob.h"
	"SubSystems/ConsoleJobs/QueryJob.cpp"
	"SubSystems/ConsoleJobs/ScreenshotJob.h"
	"SubSystems/ConsoleJobs/ScreenshotJob.cpp"
	"SubSystems/ConsoleJobs/ConsoleJobManager.h"
	"SubSystems/ConsoleJobs/ConsoleJobManager.cpp"
)

file(GLOB SubSystems_COLMAP_SRC
	"SubSystems/COLMAP/COLMAPCore.h"
	"SubSystems/COLMAP/COLMAPCameras.cpp"
	"SubSystems/COLMAP/COLMAPCameras.h"
	"SubSystems/COLMAP/COLMAPImage.cpp"
	"SubSystems/COLMAP/COLMAPImage.h"
	"SubSystems/COLMAP/COLMAPProject.cpp"
	"SubSystems/COLMAP/COLMAPProject.h"
	"SubSystems/COLMAP/COLMAPDataManager.cpp"
	"SubSystems/COLMAP/COLMAPDataManager.h"
)

file(GLOB MeshShaders_SRC
	"SubSystems/Shaders/CustomMeshShader/VS.glsl"
	"SubSystems/Shaders/CustomMeshShader/FS.glsl"
)

file(GLOB PointCloudShaders_SRC
	"SubSystems/Shaders/PointCloudColorShader/CS.glsl"
)

file(GLOB COLMAP_Shaders_SRC
	"SubSystems/Shaders/COLMAPShaders/ImagesInstancedShader_VS.glsl"
	"SubSystems/Shaders/COLMAPShaders/ImagesInstancedShader_FS.glsl"
)

file(GLOB SubSystems_VRManager_SRC
	"SubSystems/VRManager/VRManager.h"
	"SubSystems/VRManager/VRManager.cpp"
)

file(GLOB SubSystems_AnnotationManager_SRC
	"SubSystems/Annotations/PolygonPlane.h"
	"SubSystems/Annotations/PolygonPlane.cpp"
	"SubSystems/Annotations/AnnotationManager.h"
	"SubSystems/Annotations/AnnotationManager.cpp"
)

file(GLOB Tests_SRC
	"Tests/RunAllTests.h"
	"Tests/TestTools.h"
	"Tests/TestTools.cpp"
)

file(GLOB Tests_AnalysisObject_SRC
	"Tests/AnalysisObjectTests/AnalysisObjectTests.h"
	"Tests/AnalysisObjectTests/AnalysisObjectTests.cpp"
)

set(MAIN_SOURCE_FILES "")
list(APPEND MAIN_SOURCE_FILES
    "EngineInclude.h"
	"EngineInclude.cpp"
	"main.cpp"
	"HabiCAT3D.rc"
)

set(EXTRACTED_NATIVE_SCRIPTS "")
set(APP_NATIVE_SCRIPTS_SRC "")
if(USE_STATIC_RUNTIME)
	list(APPEND EXTRACTED_NATIVE_SCRIPTS
		${Unpacked_NativeScript_e1ff1a0e-000b-5f87-9b08-dcec07635c17_SRC}
	)

	list(APPEND APP_NATIVE_SCRIPTS_SRC
		${HabiCATNativeScripts_ArcBall_SRC}
	)

    add_definitions(-DGLEW_STATIC)
endif()

link_directories(${GLEW_LIB_DIR})
link_directories(${GLFW_LIB_DIR})

# add the executable
add_executable(HabiCAT3D WIN32
					     ${MAIN_SOURCE_FILES}
						 ${EXTRACTED_NATIVE_SCRIPTS}
						 ${APP_NATIVE_SCRIPTS_SRC}
						 ${MeshShaders_SRC}
						 ${PointCloudShaders_SRC}
						 ${COLMAP_Shaders_SRC}
					     # *************** SUB_SYSTEM ***************
					     ${SubSystems_SRC}
					     ${SubSystems_Layers_SRC}
						 ${SubSystems_Layers_Producers_SRC}
						 ${SubSystems_Developer_Mode_SRC}
						 ${SubSystems_VolumetricReconstruction_SRC}
					     ${SubSystems_UI_SRC}
					     ${SubSystems_ConsoleJobs_SRC}
					     ${SubSystems_ComplexityCore_SRC}
						 ${SubSystems_VRManager_SRC}
						 ${SubSystems_COLMAP_SRC}
						 ${SubSystems_AnnotationManager_SRC}
						 ${Tests_SRC}
						 ${Tests_AnalysisObject_SRC}
)

add_library(zstd STATIC ThirdParty/zstd/zstd.c ThirdParty/zstd/zstd.h)
target_include_directories(zstd PUBLIC ThirdParty/zstd)
target_compile_options(zstd PRIVATE /W0 $<IF:$<CONFIG:Debug>,/MTd,/MT>)

target_link_libraries(HabiCAT3D
	PRIVATE
		zstd
		FEBasicApplication
		FocalEngine
		FESceneGraphUI
		FocalEngine::GTest
		winmm
)

if(HABICAT_MCP_SUPPORT)
	target_compile_definitions(HabiCAT3D PRIVATE HABICAT_MCP_SUPPORT)
endif()

fe_copy_plugin_runtime(HabiCAT3D)

# Precompiled headers to improve build speed.
target_precompile_headers(HabiCAT3D PRIVATE EngineInclude.h SubSystems/CGALDeclarations.h)

source_group("Source Files" FILES ${MAIN_SOURCE_FILES})
if(USE_STATIC_RUNTIME)
	source_group("Source Files/FocalEngine/e1ff1a0e-000b-5f87-9b08-dcec07635c17" FILES ${EXTRACTED_NATIVE_SCRIPTS})
	source_group("Source Files/SubSystems/NativeScripts" FILES ${APP_NATIVE_SCRIPTS_SRC})
endif()
# *************** SUB_SYSTEM ***************
source_group("Source Files/SubSystems" FILES ${SubSystems_SRC})
source_group("Source Files/SubSystems/ComplexityCore" FILES ${SubSystems_ComplexityCore_SRC})
source_group("Source Files/SubSystems/ComplexityCore/Layers" FILES ${SubSystems_Layers_SRC})
source_group("Source Files/SubSystems/ComplexityCore/Layers/Producers" FILES ${SubSystems_Layers_Producers_SRC})
source_group("Source Files/SubSystems/DeveloperMode" FILES ${SubSystems_Developer_Mode_SRC})
source_group("Source Files/SubSystems/VolumetricReconstruction" FILES ${SubSystems_VolumetricReconstruction_SRC})
source_group("Source Files/SubSystems/UI" FILES ${SubSystems_UI_SRC})
source_group("Source Files/Shaders/Mesh/" FILES ${MeshShaders_SRC})
source_group("Source Files/Shaders/PointCloud/" FILES ${PointCloudShaders_SRC})
source_group("Source Files/Shaders/COLMAPShaders/" FILES ${COLMAP_Shaders_SRC})
source_group("Source Files/SubSystems/ConsoleJobs" FILES ${SubSystems_ConsoleJobs_SRC})
source_group("Source Files/SubSystems/VRManager" FILES ${SubSystems_VRManager_SRC})
source_group("Source Files/SubSystems/COLMAP/" FILES ${SubSystems_COLMAP_SRC})
source_group("Source Files/SubSystems/Annotations" FILES ${SubSystems_AnnotationManager_SRC})
source_group("Source Files/Tests" FILES ${Tests_SRC})
source_group("Source Files/Tests/AnalysisObjectTests" FILES ${Tests_AnalysisObject_SRC})

# set as the startup project
set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT HabiCAT3D)

include_directories(
	${GLEW_INCLUDE_DIR}
	${BASICAPP_THIRDPARTY_DIR}
	${CMAKE_CURRENT_SOURCE_DIR}/SubSystems/FocalEngine/SubSystems/FEBasicApplication/ThirdParty/imgui
	${BASICAPP_DIR}
	${FOCAL_ENGINE_THIRD_PARTY_DIR}
	"ThirdParty/"
)

fe_add_version_info(HabiCAT3D HabiCAT3D_ 0.9.5 SUFFIX WIP)