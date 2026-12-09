#include "DzSceneMeshWriter.h"
#include "DzSceneLog.h"

#include <QtCore/qmap.h>
#include <QtCore/qvector.h>
#include <cmath>

#include <dzbox3.h>
#include <dzfacegroup.h>
#include <dzfacetmesh.h>
#include <dzmap.h>
#include <dzmaterial.h>
#include <dzmatrix3.h>
#include <dznumericproperty.h>
#include <dznode.h>
#include <dzobject.h>
#include <dzshape.h>
#include <dzskeleton.h>
#include <dzface.h>
#include <dzvertexmesh.h>

namespace
{
	// Daz matrices use row vectors: world = local * M, translation in row 3
	struct Affine
	{
		double m[3][3];
		double t[3];
	};

	Affine toAffine(const DzMatrix3& matrix)
	{
		Affine a;
		for (int row = 0; row < 3; row++)
		{
			const float* values = matrix.rowPointer(row);
			a.m[row][0] = values[0];
			a.m[row][1] = values[1];
			a.m[row][2] = values[2];
		}
		const float* translation = matrix.rowPointer(3);
		a.t[0] = translation[0];
		a.t[1] = translation[1];
		a.t[2] = translation[2];
		return a;
	}

	DzSceneVec3 apply(const Affine& a, double x, double y, double z)
	{
		return DzSceneVec3(
			x * a.m[0][0] + y * a.m[1][0] + z * a.m[2][0] + a.t[0],
			x * a.m[0][1] + y * a.m[1][1] + z * a.m[2][1] + a.t[1],
			x * a.m[0][2] + y * a.m[1][2] + z * a.m[2][2] + a.t[2]);
	}

	bool invert(const Affine& a, Affine& out)
	{
		const double (&m)[3][3] = a.m;
		const double det =
			m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
			m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
			m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
		if (std::fabs(det) < 1e-12)
		{
			return false;
		}
		const double inv = 1.0 / det;
		out.m[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * inv;
		out.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * inv;
		out.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * inv;
		out.m[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * inv;
		out.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * inv;
		out.m[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * inv;
		out.m[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * inv;
		out.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * inv;
		out.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * inv;
		// local = (world - t) * M^-1  ->  translation part is -t * M^-1
		for (int col = 0; col < 3; col++)
		{
			out.t[col] = -(a.t[0] * out.m[0][col] + a.t[1] * out.m[1][col] + a.t[2] * out.m[2][col]);
		}
		return true;
	}

	double length(const DzSceneVec3& v)
	{
		return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
	}

}

bool DzSceneMeshWriter::extract(DzNode* node, Space space, DzSceneMeshData& outData, Result& outResult, QString& errorMessage,
	const Options& options)
{
	outData = DzSceneMeshData();
	outResult = Result();

	DzObject* object = node ? node->getObject() : nullptr;
	DzShape* shape = object ? object->getCurrentShape() : nullptr;
	if (object == nullptr || shape == nullptr)
	{
		errorMessage = QString("\"%1\" has no geometry.").arg(node ? node->getLabel() : QString());
		return false;
	}

	// Make sure the viewport cache is current (pose, morphs, viewport SubD)
	DzSceneLog::write(QString("  \"%1\": updating the viewport geometry").arg(node->getLabel()));
	node->finalize(false);

	DzFacetMesh* mesh = dynamic_cast<DzFacetMesh*>(object->getCachedGeom());
	if (mesh == nullptr || mesh->getNumVertices() == 0)
	{
		errorMessage = QString("\"%1\" has no cached polygon geometry (strand-based hair, for example, has none).").arg(node->getLabel());
		return false;
	}

	DzNumericProperty* subdLevel = qobject_cast<DzNumericProperty*>(shape->findProperty("SubDIALevel"));
	outResult.subdivisionLevel = subdLevel ? (int)(subdLevel->getDoubleValue() + 0.5) : -1;

	DzSceneLog::write(QString("  \"%1\": %2 vertices, %3 facets; reading vertices").arg(node->getLabel()).arg(mesh->getNumVertices()).arg(mesh->getNumFacets()));

	// Daz caches every node's geometry in world space (risk R1, settled in M6).
	// The node's world matrix works on geometry relative to the node's origin
	// (its center point), so local space is the cache times the inverse matrix.
	outResult.bCacheWasWorldSpace = true;
	Affine transform;
	bool bTransform = false;
	const Affine world = toAffine(node->getWSTransform());
	if (space == LocalSpace)
	{
		if (!invert(world, transform))
		{
			errorMessage = QString("\"%1\" has a world transform that can't be inverted (zero scale?).").arg(node->getLabel());
			return false;
		}
		bTransform = true;
	}

	const int numVertices = mesh->getNumVertices();
	const DzPnt3* vertices = mesh->getVerticesPtr();
	outData.positions.resize(numVertices);

	// Moving world vertices back into local space leaves float noise, and then two
	// copies of the same prop at different places would not hash the same. When
	// the cache is just the unposed base geometry moved into place, use the base
	// geometry minus the node's origin: the exact local vertices.
	if (space == LocalSpace)
	{
		DzVertexMesh* base = dynamic_cast<DzVertexMesh*>(shape->getGeometry());
		if (base && base->getNumVertices() == numVertices)
		{
			const DzPnt3* baseVertices = base->getVerticesPtr();
			const DzVec3 origin = node->getOrigin();
			const DzVec3 candidates[2] = { origin, DzVec3(0.0f, 0.0f, 0.0f) };
			for (int c = 0; c < 2 && !outResult.bUsedBaseGeometry; c++)
			{
				const DzVec3& o = candidates[c];
				bool bMatches = true;
				for (int i = 0; i < numVertices && bMatches; i++)
				{
					const double lx = (double)baseVertices[i][0] - o.m_x;
					const double ly = (double)baseVertices[i][1] - o.m_y;
					const double lz = (double)baseVertices[i][2] - o.m_z;
					const DzSceneVec3 moved = apply(world, lx, ly, lz);
					const double tolerance = 1e-3 * (1.0 + std::fabs(vertices[i][0]) + std::fabs(vertices[i][1]) + std::fabs(vertices[i][2]));
					bMatches = std::fabs(moved.x - vertices[i][0]) < tolerance
						&& std::fabs(moved.y - vertices[i][1]) < tolerance
						&& std::fabs(moved.z - vertices[i][2]) < tolerance;
				}
				if (bMatches)
				{
					for (int i = 0; i < numVertices; i++)
					{
						outData.positions[i] = DzSceneVec3((double)baseVertices[i][0] - o.m_x, (double)baseVertices[i][1] - o.m_y, (double)baseVertices[i][2] - o.m_z);
					}
					outResult.bUsedBaseGeometry = true;
					DzSceneLog::write(QString("  \"%1\": cache is the base geometry moved into place; using exact local vertices (origin %2, %3, %4)")
						.arg(node->getLabel()).arg(o.m_x).arg(o.m_y).arg(o.m_z));
				}
			}
		}
	}

	if (!outResult.bUsedBaseGeometry)
	{
		for (int i = 0; i < numVertices; i++)
		{
			outData.positions[i] = bTransform
				? apply(transform, vertices[i][0], vertices[i][1], vertices[i][2])
				: DzSceneVec3(vertices[i][0], vertices[i][1], vertices[i][2]);
		}
	}

	// An instanced figure is baked relative to its root, so each copy can be placed by transform
	if (space == WorldSpace && options.relativeTo)
	{
		Affine toRelative;
		if (!invert(toAffine(options.relativeTo->getWSTransform()), toRelative))
		{
			errorMessage = QString("\"%1\" has a world transform that can't be inverted (zero scale?).").arg(options.relativeTo->getLabel());
			return false;
		}
		for (int i = 0; i < numVertices; i++)
		{
			const DzSceneVec3 p = outData.positions[i];
			outData.positions[i] = apply(toRelative, p.x, p.y, p.z);
		}
	}

	DzSceneLog::write(QString("  \"%1\": reading UVs").arg(node->getLabel()));
	// UVs (UDIM tiles are kept as they are: u in [1,2) is tile 1002, and so on)
	DzMap* uvMap = mesh->getUVs();
	const int numUVs = uvMap ? uvMap->getNumValues() : 0;
	if (numUVs > 0)
	{
		const bool b2D = uvMap->getNumDimensions() == 2;
		outData.uvs.resize(numUVs);
		for (int i = 0; i < numUVs; i++)
		{
			const DzVec3 uv = b2D ? uvMap->getPnt2Vec(i) : uvMap->getPnt3Vec(i);
			outData.uvs[i] = DzSceneVec3(uv.m_x, uv.m_y, 0.0);
		}
	}
	else
	{
		outData.uvs.append(DzSceneVec3());
	}

	DzSceneLog::write(QString("  \"%1\": reading %2 UVs done; reading polygons").arg(node->getLabel()).arg(outData.uvs.size()));
	// Polygons, with material slots limited to surfaces that are used
	QMap<int, int> groupToSlot;
	const int numFacets = mesh->getNumFacets();
	const DzFacet* facets = mesh->getFacetsPtr();

	// Faces hidden in Daz (Geometry Editor, hidden body parts) carry the hidden bit.
	// If the cache doesn't carry it but the base mesh does, the base flags apply
	// when the face counts match (SubD 0); otherwise the export warns.
	const unsigned char* facetFlags = mesh->getFacetFlagsPtr();
	const auto countHidden = [](const unsigned char* flags, int count) {
		int hidden = 0;
		for (int i = 0; flags && i < count; i++)
		{
			if (flags[i] & DZ_HIDDEN_FACE_BIT) hidden++;
		}
		return hidden;
	};
	if (countHidden(facetFlags, numFacets) == 0)
	{
		DzFacetMesh* base = dynamic_cast<DzFacetMesh*>(shape->getGeometry());
		const int baseHidden = base ? countHidden(base->getFacetFlagsPtr(), base->getNumFacets()) : 0;
		if (baseHidden > 0 && base->getNumFacets() == numFacets)
		{
			facetFlags = base->getFacetFlagsPtr();
		}
		else if (baseHidden > 0)
		{
			outResult.unmatchedHiddenFaces = baseHidden;
		}
	}

	// Geograft whose faces Daz did not merge into the body: leave out the body
	// faces the graft replaces. They are indices into the base mesh, so this only
	// works when the cached mesh has the base mesh's faces (SubD 0, not merged).
	bool bRemoveHidden = false;
	if (!options.hiddenBaseFaces.isEmpty())
	{
		DzFacetMesh* base = dynamic_cast<DzFacetMesh*>(shape->getGeometry());
		const int baseFacets = base ? base->getNumFacets() : -1;
		if (numFacets == baseFacets)
		{
			bRemoveHidden = true;
		}
		else
		{
			DzSceneLog::write(QString("  \"%1\": %2 cached faces, base has %3; not removing %4 geograft faces by index")
				.arg(node->getLabel()).arg(numFacets).arg(baseFacets).arg(options.hiddenBaseFaces.size()));
		}
	}

	outData.polyStart.reserve(numFacets + 1);
	outData.polyMaterial.reserve(numFacets);
	outData.cornerVertex.reserve(numFacets * 4);
	outData.cornerUV.reserve(numFacets * 4);
	for (int f = 0; f < numFacets; f++)
	{
		const DzFacet& facet = facets[f];
		const int numCorners = facet.isQuad() ? 4 : 3;
		bool bValid = true;
		for (int c = 0; c < numCorners; c++)
		{
			if (facet.m_vertIdx[c] < 0 || facet.m_vertIdx[c] >= numVertices)
			{
				bValid = false;
			}
		}
		if (!bValid)
		{
			continue;
		}
		if (facetFlags && (facetFlags[f] & DZ_HIDDEN_FACE_BIT))
		{
			outResult.hiddenFacetsSkipped++;
			continue;
		}
		if (bRemoveHidden && options.hiddenBaseFaces.contains(f))
		{
			outResult.hiddenFacesRemoved++;
			continue;
		}

		const int group = facet.m_materialIdx;
		QMap<int, int>::const_iterator slot = groupToSlot.constFind(group);
		if (slot == groupToSlot.constEnd())
		{
			DzMaterialFaceGroup* materialGroup = group < mesh->getNumMaterialGroups() ? mesh->getMaterialGroup(group) : nullptr;
			const QString surface = materialGroup ? materialGroup->getName() : QString("Surface%1").arg(group);
			slot = groupToSlot.insert(group, outData.surfaces.size());
			outData.surfaces.append(surface);
		}

		outData.polyStart.append(outData.cornerVertex.size());
		outData.polyMaterial.append(slot.value());
		for (int c = 0; c < numCorners; c++)
		{
			outData.cornerVertex.append(facet.m_vertIdx[c]);
			const int uvIndex = facet.m_uvwIdx[c];
			outData.cornerUV.append(uvIndex >= 0 && uvIndex < outData.uvs.size() ? uvIndex : 0);
		}
	}
	outData.polyStart.append(outData.cornerVertex.size());

	if (outResult.hiddenFacetsSkipped > 0)
	{
		DzSceneLog::write(QString("  \"%1\": %2 faces hidden in Daz were left out").arg(node->getLabel()).arg(outResult.hiddenFacetsSkipped));
	}
	if (outData.getNumPolygons() == 0)
	{
		errorMessage = QString("\"%1\" has no polygons.").arg(node->getLabel());
		return false;
	}

	// Smoothing follows each surface's Smooth / Smoothing Angle settings, as in the viewport
	QVector<double> smoothingAngles(outData.surfaces.size(), DZ_DEFAULT_SMOOTH_ANGLE);
	for (int s = 0; s < outData.surfaces.size(); s++)
	{
		for (int m = 0; m < shape->getNumMaterials(); m++)
		{
			DzMaterial* material = shape->getMaterial(m);
			if (material && material->getName() == outData.surfaces[s])
			{
				smoothingAngles[s] = material->isSmoothingOn() ? material->getSmoothingAngle() : 0.0;
				break;
			}
		}
	}
	DzSceneLog::write(QString("  \"%1\": computing normals").arg(node->getLabel()));
	computeNormals(outData, smoothingAngles);

	outResult.numVertices = outData.positions.size();
	outResult.numPolygons = outData.getNumPolygons();
	return true;
}

void DzSceneMeshWriter::computeNormals(DzSceneMeshData& data, const QVector<double>& smoothingAngles)
{
	const int numPolygons = data.getNumPolygons();

	// Area weighted face normals (Newell's method handles non-planar quads)
	QVector<DzSceneVec3> faceNormal(numPolygons);
	QVector<DzSceneVec3> faceUnit(numPolygons);
	for (int poly = 0; poly < numPolygons; poly++)
	{
		DzSceneVec3 n;
		const int start = data.polyStart[poly];
		const int end = data.polyStart[poly + 1];
		for (int corner = start; corner < end; corner++)
		{
			const DzSceneVec3& a = data.positions[data.cornerVertex[corner]];
			const DzSceneVec3& b = data.positions[data.cornerVertex[corner + 1 < end ? corner + 1 : start]];
			n.x += (a.y - b.y) * (a.z + b.z);
			n.y += (a.z - b.z) * (a.x + b.x);
			n.z += (a.x - b.x) * (a.y + b.y);
		}
		faceNormal[poly] = n;
		const double len = length(n);
		faceUnit[poly] = len > 0.0 ? DzSceneVec3(n.x / len, n.y / len, n.z / len) : DzSceneVec3(0.0, 1.0, 0.0);
	}

	// Polygons around each vertex
	QVector<int> adjacencyStart(data.positions.size() + 1, 0);
	for (int corner = 0; corner < data.cornerVertex.size(); corner++)
	{
		adjacencyStart[data.cornerVertex[corner] + 1]++;
	}
	for (int v = 0; v < data.positions.size(); v++)
	{
		adjacencyStart[v + 1] += adjacencyStart[v];
	}
	QVector<int> adjacency(data.cornerVertex.size());
	QVector<int> fill = adjacencyStart;
	for (int poly = 0; poly < numPolygons; poly++)
	{
		for (int corner = data.polyStart[poly]; corner < data.polyStart[poly + 1]; corner++)
		{
			adjacency[fill[data.cornerVertex[corner]]++] = poly;
		}
	}

	// Each corner averages the neighbouring faces within its surface's smoothing angle
	data.cornerNormal.resize(data.cornerVertex.size());
	const double degToRad = 3.14159265358979323846 / 180.0;
	for (int poly = 0; poly < numPolygons; poly++)
	{
		const double angle = smoothingAngles.value(data.polyMaterial[poly], DZ_DEFAULT_SMOOTH_ANGLE);
		const double cosLimit = std::cos(angle * degToRad);
		const DzSceneVec3& own = faceUnit[poly];
		for (int corner = data.polyStart[poly]; corner < data.polyStart[poly + 1]; corner++)
		{
			DzSceneVec3 sum;
			if (angle <= 0.0)
			{
				sum = own;
			}
			else
			{
				const int v = data.cornerVertex[corner];
				for (int i = adjacencyStart[v]; i < adjacencyStart[v + 1]; i++)
				{
					const int other = adjacency[i];
					const DzSceneVec3& u = faceUnit[other];
					if (other == poly || own.x * u.x + own.y * u.y + own.z * u.z >= cosLimit)
					{
						sum.x += faceNormal[other].x;
						sum.y += faceNormal[other].y;
						sum.z += faceNormal[other].z;
					}
				}
			}
			const double len = length(sum);
			data.cornerNormal[corner] = len > 0.0 ? DzSceneVec3(sum.x / len, sum.y / len, sum.z / len) : own;
		}
	}
}
