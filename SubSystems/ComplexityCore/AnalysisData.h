#pragma once
#include "../../EngineInclude.h"
using namespace FocalEngine;

const std::vector<FEFileSystem::FileDialogFilter> RUGOSITY_LOAD_FILE_FILTER =
{
	{ "Supported files (*.obj; *.ply; *.las; *.laz; *.rug)", { "obj", "ply", "las", "laz", "rug" } }
};

const std::vector<FEFileSystem::FileDialogFilter> RUGOSITY_SAVE_FILE_FILTER =
{
	{ "Rugosity file (*.rug)", { "rug" } }
};

enum class DATA_SOURCE_TYPE
{
	UNKNOWN = -1,
	MESH = 0,
	POINT_CLOUD = 1
};

class ResourceAnalysisData
{
	friend class AnalysisObjectManager;
	friend class AnalysisObjectManager;

	FEAABB AABB;

public:
	virtual ~ResourceAnalysisData() {}

	FEAABB GetAABB() { return AABB; }
	// Transform is saved here beacause in console mode there is no entity to hold it
	FETransformComponent* Position = new FETransformComponent();
};

// Vertices, normals and centroids of triangles are read through indices, without a second copy in memory.
struct MeshTriangles
{
	const std::vector<double>& Vertices;
	const std::vector<int>& Indices;

	size_t size() const { return Indices.size() / 3; }
	std::array<glm::dvec3, 3> operator[](size_t TriangleIndex) const
	{
		std::array<glm::dvec3, 3> Result;
		for (size_t i = 0; i < 3; i++)
			Result[i] = glm::make_vec3(&Vertices[static_cast<size_t>(Indices[TriangleIndex * 3 + i]) * 3]);

		return Result;
	}
};

struct MeshTrianglesNormals
{
	const std::vector<float>& Normals;
	const std::vector<int>& Indices;

	bool empty() const { return Normals.empty(); }
	std::array<glm::vec3, 3> operator[](size_t TriangleIndex) const
	{
		std::array<glm::vec3, 3> Result;
		for (size_t i = 0; i < 3; i++)
			Result[i] = glm::make_vec3(&Normals[static_cast<size_t>(Indices[TriangleIndex * 3 + i]) * 3]);

		return Result;
	}
};

struct MeshTrianglesCentroids
{
	const MeshTriangles& Triangles;

	size_t size() const { return Triangles.size(); }
	glm::dvec3 operator[](size_t TriangleIndex) const
	{
		const std::array<glm::dvec3, 3> Triangle = Triangles[TriangleIndex];
		return (Triangle[0] + Triangle[1] + Triangle[2]) / 3.0;
	}
};

class MeshAnalysisData : public ResourceAnalysisData
{
	friend class AnalysisObjectManager;
	friend class AnalysisObjectManager;

	double TotalArea = 0.0;
	glm::vec3 AverageNormal = glm::vec3();

	GLuint FirstLayerBufferID = 0;
	GLuint SecondLayerBufferID = 0;

	int HeatMapType = 5;

	float MeasuredRugosityAreaRadius = -1.0f;
	glm::vec3 MeasuredRugosityAreaCenter = glm::vec3(0.0f);

	float UnselectedAreaSaturationFactor = 0.3f;
	float UnselectedAreaBrightnessFactor = 0.2f;

	std::vector<GLuint> InterpolationLayerBufferIDs;
public:
	MeshAnalysisData() = default;
	MeshAnalysisData(const MeshAnalysisData&) = delete;

	double GetTotalArea();

	std::vector<double> Vertices;
	std::vector<float> Colors;
	std::vector<float> UVs;
	std::vector<float> Tangents;
	std::vector<int> Indices;
	std::vector<float> Normals;

	std::vector<int> TriangleSelected;

	MeshTriangles Triangles{ Vertices, Indices };
	std::vector<double> TrianglesArea;

	MeshTrianglesNormals TrianglesNormals{ Normals, Indices };
	MeshTrianglesCentroids TrianglesCentroids{ Triangles };

	glm::vec3 GetAverageNormal();
	void UpdateAverageNormal();

	GLuint GetFirstLayerBufferID();
	GLuint GetSecondLayerBufferID();

	int GetHeatMapType();
	void SetHeatMapType(int NewValue);

	void GetMeasuredRugosityArea(float& Radius, glm::vec3& Center);
	void ClearMeasuredRugosityArea();

	float GetUnselectedAreaSaturationFactor();
	void SetUnselectedAreaSaturationFactor(float NewValue);
	float GetUnselectedAreaBrightnessFactor();
	void SetUnselectedAreaBrightnessFactor(float NewValue);
};

class PointCloudAnalysisData : public ResourceAnalysisData
{
	friend class AnalysisObjectManager;
public:
	std::vector<FEPointCloudVertexDouble> RawPointCloudData;
	std::vector<std::array<unsigned char, 4>> OriginalColors;
};

class DataLayer;
class AnalysisObject
{
	friend class AnalysisObjectManager;
	friend class LayerManager;

	FEUUID ID;
	std::string Name;
	std::string FilePath;

	bool bRenderInScene = true;

	ResourceAnalysisData* AnalysisData = nullptr;
	DATA_SOURCE_TYPE Type = DATA_SOURCE_TYPE::UNKNOWN;

	FEUUID ActiveLayerID;

	FEObject* EngineResource = nullptr;
	FEEntity* Entity = nullptr;
	// On load elemets could be shifted to prevent precision issues, this variable is used to store applied shift.
	glm::dvec3 AppliedShift;
public:
	AnalysisObject();
	~AnalysisObject();

	FEUUID GetID();
	std::string GetName();
	void SetName(std::string NewName);
	std::string GetFilePath();

	ResourceAnalysisData* GetAnalysisData();
	MeshAnalysisData* GetMeshAnalysisData();
	PointCloudAnalysisData* GetPointCloudAnalysisData();
	DATA_SOURCE_TYPE GetType();
	FEObject* GetEngineResource();
	FEEntity* GetEntity();

	std::vector<DataLayer*> Layers;

	size_t GetLayerCount();

	DataLayer* GetActiveLayer();
	int GetActiveLayerIndex();
	bool SetActiveLayer(FEUUID LayerID, bool bForceUpdate = false);
	void ClearActiveLayer();
	bool RemoveLayer(FEUUID LayerID);

	bool AddLayer(DataLayer* NewLayer);
	DataLayer* GetLayer(FEUUID LayerID);

	glm::dvec3 GetAppliedShift();
};