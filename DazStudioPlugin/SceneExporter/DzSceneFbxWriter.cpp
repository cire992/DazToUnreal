#include "DzSceneFbxWriter.h"

#include <QtCore/qcryptographichash.h>

#include "OpenFBXInterface.h"

bool DzSceneFbxWriter::write(const DzSceneMeshData& data, const QString& meshName, const QStringList& slotNames, const QString& filePath, QString& errorMessage)
{
	const int numPolygons = data.getNumPolygons();
	if (data.positions.isEmpty() || numPolygons == 0)
	{
		errorMessage = QString("%1 has no polygons.").arg(meshName);
		return false;
	}
	if (slotNames.size() != data.surfaces.size())
	{
		errorMessage = QString("%1: %2 slot names for %3 surfaces.").arg(meshName).arg(slotNames.size()).arg(data.surfaces.size());
		return false;
	}

	OpenFBXInterface* fbxInterface = OpenFBXInterface::GetInterface();
	FbxScene* scene = fbxInterface->CreateScene(meshName);
	if (scene == nullptr)
	{
		errorMessage = QString("Unable to create an FBX scene for %1.").arg(meshName);
		return false;
	}

	// Daz space. Unreal's FBX importer converts it to Z up, like the bridge's own FBX files.
	scene->GetGlobalSettings().SetAxisSystem(FbxAxisSystem::MayaYUp);
	scene->GetGlobalSettings().SetSystemUnit(FbxSystemUnit::cm);

	const QByteArray meshNameUtf8 = meshName.toUtf8();
	FbxMesh* mesh = FbxMesh::Create(scene, meshNameUtf8.constData());

	mesh->InitControlPoints(data.positions.size());
	FbxVector4* controlPoints = mesh->GetControlPoints();
	for (int i = 0; i < data.positions.size(); i++)
	{
		const DzSceneVec3& p = data.positions[i];
		controlPoints[i] = FbxVector4(p.x, p.y, p.z);
	}

	FbxGeometryElementMaterial* materialElement = mesh->CreateElementMaterial();
	materialElement->SetMappingMode(FbxGeometryElement::eByPolygon);
	materialElement->SetReferenceMode(FbxGeometryElement::eIndexToDirect);

	FbxGeometryElementNormal* normalElement = mesh->CreateElementNormal();
	normalElement->SetMappingMode(FbxGeometryElement::eByPolygonVertex);
	normalElement->SetReferenceMode(FbxGeometryElement::eDirect);

	FbxGeometryElementUV* uvElement = mesh->CreateElementUV("UVMap");
	uvElement->SetMappingMode(FbxGeometryElement::eByPolygonVertex);
	uvElement->SetReferenceMode(FbxGeometryElement::eIndexToDirect);
	for (int i = 0; i < data.uvs.size(); i++)
	{
		uvElement->GetDirectArray().Add(FbxVector2(data.uvs[i].x, data.uvs[i].y));
	}

	const bool bHasNormals = data.cornerNormal.size() == data.cornerVertex.size();
	for (int poly = 0; poly < numPolygons; poly++)
	{
		mesh->BeginPolygon(data.polyMaterial[poly]);
		for (int corner = data.polyStart[poly]; corner < data.polyStart[poly + 1]; corner++)
		{
			// UV indices are added by hand below, so AddPolygon gets no UV index
			mesh->AddPolygon(data.cornerVertex[corner]);
			uvElement->GetIndexArray().Add(data.cornerUV[corner]);
			if (bHasNormals)
			{
				const DzSceneVec3& n = data.cornerNormal[corner];
				normalElement->GetDirectArray().Add(FbxVector4(n.x, n.y, n.z, 0.0));
			}
		}
		mesh->EndPolygon();
	}
	if (!bHasNormals)
	{
		mesh->RemoveElementNormal(normalElement);
	}

	FbxNode* node = FbxNode::Create(scene, meshNameUtf8.constData());
	node->SetNodeAttribute(mesh);
	node->SetShadingMode(FbxNode::eTextureShading);
	foreach (const QString& slot, slotNames)
	{
		const QByteArray materialName = slot.toUtf8();
		FbxSurfaceLambert* material = FbxSurfaceLambert::Create(scene, materialName.constData());
		node->AddMaterial(material);
	}
	scene->GetRootNode()->AddChild(node);

	const bool bSaved = fbxInterface->SaveScene(scene, filePath);
	if (!bSaved)
	{
		errorMessage = QString("Unable to write %1: %2").arg(filePath).arg(fbxInterface->GetErrorString());
	}
	scene->Destroy();
	return bSaved;
}

DzSceneMeshData DzSceneMeshData::subset(const QStringList& keepSurfaces) const
{
	DzSceneMeshData out;
	QVector<int> slotMap(surfaces.size(), -1);
	for (int s = 0; s < surfaces.size(); s++)
	{
		if (keepSurfaces.contains(surfaces[s]))
		{
			slotMap[s] = out.surfaces.size();
			out.surfaces.append(surfaces[s]);
		}
	}

	QVector<int> vertexMap(positions.size(), -1);
	QVector<int> uvMap(uvs.size(), -1);
	const bool bHasNormals = cornerNormal.size() == cornerVertex.size();
	const int numPolygons = getNumPolygons();
	for (int poly = 0; poly < numPolygons; poly++)
	{
		const int slot = slotMap.value(polyMaterial[poly], -1);
		if (slot < 0)
		{
			continue;
		}
		out.polyStart.append(out.cornerVertex.size());
		out.polyMaterial.append(slot);
		for (int corner = polyStart[poly]; corner < polyStart[poly + 1]; corner++)
		{
			const int v = cornerVertex[corner];
			if (vertexMap[v] < 0)
			{
				vertexMap[v] = out.positions.size();
				out.positions.append(positions[v]);
			}
			const int uv = cornerUV[corner];
			if (uvMap[uv] < 0)
			{
				uvMap[uv] = out.uvs.size();
				out.uvs.append(uvs[uv]);
			}
			out.cornerVertex.append(vertexMap[v]);
			out.cornerUV.append(uvMap[uv]);
			if (bHasNormals)
			{
				out.cornerNormal.append(cornerNormal[corner]);
			}
		}
	}
	out.polyStart.append(out.cornerVertex.size());
	if (out.uvs.isEmpty())
	{
		out.uvs.append(DzSceneVec3());
	}
	return out;
}

QString DzSceneFbxWriter::contentHash(const DzSceneMeshData& data, const QStringList& slotNames)
{
	QCryptographicHash hash(QCryptographicHash::Md5);
	hash.addData(reinterpret_cast<const char*>(data.positions.constData()), data.positions.size() * (int)sizeof(DzSceneVec3));
	hash.addData(reinterpret_cast<const char*>(data.polyStart.constData()), data.polyStart.size() * (int)sizeof(int));
	hash.addData(reinterpret_cast<const char*>(data.polyMaterial.constData()), data.polyMaterial.size() * (int)sizeof(int));
	hash.addData(reinterpret_cast<const char*>(data.cornerVertex.constData()), data.cornerVertex.size() * (int)sizeof(int));
	hash.addData(reinterpret_cast<const char*>(data.cornerUV.constData()), data.cornerUV.size() * (int)sizeof(int));
	hash.addData(reinterpret_cast<const char*>(data.cornerNormal.constData()), data.cornerNormal.size() * (int)sizeof(DzSceneVec3));
	hash.addData(reinterpret_cast<const char*>(data.uvs.constData()), data.uvs.size() * (int)sizeof(DzSceneVec3));
	foreach (const QString& slot, slotNames)
	{
		hash.addData(slot.toUtf8());
		hash.addData("\n", 1);
	}
	return QString(hash.result().toHex());
}
