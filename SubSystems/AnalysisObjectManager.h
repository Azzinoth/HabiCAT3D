#pragma once
#include "ComplexityCore/Layers/DataLayer.h"
#include "../SubSystems/UI/UIWaitModalPopup.h"
#include "RUGArrays.h"
using namespace FocalEngine;

class FECGALWrapper;
class AnalysisObjectManager
{
	friend FECGALWrapper;
public:
	SINGLETON_PUBLIC_PART(AnalysisObjectManager)

	FEShader* CustomMeshShader = nullptr;
	FEMaterial* CustomMaterial = nullptr;

	FEShader* PointCloudRecoloringShader = nullptr;
	GLuint TurboColorBuffer = -1;

	void ClearAll();

	AnalysisObject* ImportOBJ(const char* FilePath, bool bForceOneMesh);
	void LoadResource(std::string FilePath);
	AnalysisObject* CreateAnalysisObject(std::vector<FEPointCloudVertex>& RawPointCloudData, std::string ObjectName = "Unnamed Point Cloud");

	bool SaveToRUGFile(std::string FilePath, std::string* ErrorMessage = nullptr);
	void SaveToRUGFileAskForFilePath();

	size_t GetAnalysisObjectCount();
	AnalysisObject* GetAnalysisObjectByID(FEUUID ID);
	AnalysisObject* GetAnalysisObjectByEntityID(FEUUID EntityID);
	std::vector<FEUUID> GetAnalysisObjectsIDList();

	bool SetActiveAnalysisObject(FEUUID ID);
	AnalysisObject* GetActiveAnalysisObject();
	FEEntity* GetActiveEntity();

	bool DeleteAnalysisObject(FEUUID ID);

	void AddOnActiveObjectChangeCallback(std::function<void(AnalysisObject*)> Callback);
	void AddOnObjectDeleteCallback(std::function<void(AnalysisObject*)> Callback);
	void AddOnObjectLoadCallback(std::function<void(AnalysisObject*)> Callback);

	void ComplexityMetricDataToGPU(FEUUID LayerID, int GPULayerIndex = 0);
	void RecolorPointCloud(AnalysisObject* Object);

	int GetTriangleIndexUnderMouse(float* HitDistance = nullptr);
	int GetTriangleIndexUnderRay(glm::dvec3 MouseRay, float* HitDistance = nullptr);
	bool SelectTriangleByIndex(int TriangleIndex);

	std::vector<int> GetTriangleIndexesInRadius(float Radius);
	std::vector<int> GetTriangleIndexesInRadius(float Radius, glm::dvec3 MouseRay);
	bool SelectTrianglesByIndexes(std::vector<int> TriangleIndexes);

	glm::vec3 IntersectTriangle(glm::dvec3 MouseRay);

	FEAABB GetAllObjectsAABB();
	double GetAllMeshObjectsTotalArea();
	glm::vec3 GetAllMeshObjectsAverageNormal();
private:
	SINGLETON_PRIVATE_PART(AnalysisObjectManager)

	float CheckRUGFileVersion(std::string FilePath);

	void OnAnalysisObjectLoad(AnalysisObject* NewObject);
	AnalysisObject* LoadRUGFile(std::string FilePath);
	bool LoadRUGFile_V0_9_1(std::string FilePath);
	void SaveAnalysisDataToRUGFile(std::fstream& File, AnalysisObject* Object);

	void LoadMeshDataFromRUGFile(std::fstream& File, AnalysisObject* Object, RUGArrayReader& Reader);
	void SaveMeshDataToRUGFile(std::fstream& File, AnalysisObject* Object);

	void LoadPointCloudDataFromRUGFile(std::fstream& File, AnalysisObject* Object, std::vector<FEPointCloudVertex>& Points, RUGArrayReader& Reader);
	void SavePointCloudToRUGFile(std::fstream& File, AnalysisObject* Object);

	void LoadLayersDataFromRUGFile(std::fstream& File, AnalysisObject* Object, RUGArrayReader& Reader);
	void CreateMeshFromRUGFileData(AnalysisObject* Object);
	void CreatePointCloudFromRUGFileData(AnalysisObject* Object, std::vector<FEPointCloudVertex>& Points);
	void SaveLayersDataToRUGFile(std::fstream& File, AnalysisObject* Object);

	void LoadAnnotationsDataFromRUGFile(std::fstream& File, AnalysisObject* Object);
	void SaveAnnotationsDataToRUGFile(std::fstream& File, AnalysisObject* Object);

	std::vector<std::function<void(AnalysisObject*)>> ClientOnLoadCallbacks;
	std::vector<std::function<void(AnalysisObject*)>> ClientOnActiveObjectChangeCallbacks;
	std::vector<std::function<void(AnalysisObject*)>> ClientOnObjectDeleteCallbacks;

	std::unordered_map<FEUUID, AnalysisObject*> AnalysisObjects;
	FEUUID ActiveAnalysisObjectID;
	void CalculateGeometryData(MeshAnalysisData* Data);
	MeshAnalysisData* ExtractAdditionalGeometryData(std::vector<double>& Vertices, std::vector<float>& Colors, std::vector<float>& UVs, std::vector<float>& Tangents, std::vector<int>& Indices, std::vector<float>& Normals);
	PointCloudAnalysisData* ExtractAdditionalGeometryData(FEPointCloud* PointCloud);
	PointCloudAnalysisData* ExtractAdditionalGeometryData(std::vector<FEPointCloudVertex>& PointCloudVertices, FEAABB PointCloudAABB);

	void InitializeSceneObjects(AnalysisObject* NewAnalysisObject);

	void UpdateMeshUniforms(AnalysisObject* Object);
	static void BeforeRender(FEEntity* CurrentEntity);

	static std::vector<int> GetVertexAttributeIndexes(int InterpolationLayerCount);
};

#define ANALYSIS_OBJECT_MANAGER AnalysisObjectManager::GetInstance()