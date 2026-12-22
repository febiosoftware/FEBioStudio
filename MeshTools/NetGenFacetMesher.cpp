/*This file is part of the FEBio Studio source code and is licensed under the MIT license
listed below.

See Copyright-FEBio-Studio.txt for details.

Copyright (c) 2021 University of Utah, The Trustees of Columbia University in
the City of New York, and others.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.*/
#include "NetGenFacetMesher.h"
#include <MeshLib/FSMesh.h>
#include <FSCore/FSLogger.h>
#include <map>
#include <vector>
#include <algorithm>
#include <cmath>

#ifdef _MSC_VER
#define NO_PARALLEL_THREADS
#define NOMINMAX
#endif

#ifdef HAS_NETGEN
#include <cstddef>
namespace nglib {
#include <nglib.h>
}
#include <meshing.hpp>

using namespace nglib;
using namespace netgen;
#endif

NetGenFacetMesher::NetGenFacetMesher(GObject& o) : NetGenMesher(o)
{
}

FSMesh* NetGenFacetMesher::BuildMesh()
{
#ifdef HAS_NETGEN
	if (m_patch.empty())
	{
		setErrorString("No face data to mesh.");
		return nullptr;
	}

	FSMesh* result = BuildWithNetGen();
	if (result) return result;

	// NetGen could not mesh this patch (it typically has trouble with open surfaces), so
	// convert the patch's triangulation to a quad-dominant mesh instead.
	FSLogger::Write("NetGen failed on this surface (%s). Falling back to merging the existing triangulation into quads (no element size control).\n", GetErrorString().c_str());
	setErrorString("");
	return PairTrianglesToQuads(m_patch, GetBoolValue(NetGenMesher::QUADMESH));
#else
	setErrorString("This version of FEBio Studio was not built with NetGen support.");
	return PairTrianglesToQuads(m_patch, GetBoolValue(NetGenMesher::QUADMESH));
#endif
}

#ifdef HAS_NETGEN
FSMesh* NetGenFacetMesher::BuildWithNetGen()
{
	Ng_Init();

	// build the STL-type geometry
	Ng_STL_Geometry* geom = Ng_STL_NewGeometry();
	for (int i = 0; i < m_patch.Triangles(); ++i)
	{
		double p[3][3];
		for (int k = 0; k < 3; ++k)
		{
			const vec3d& r = m_patch.pts[m_patch.tri[3 * i + k]];
			p[k][0] = r.x; p[k][1] = r.y; p[k][2] = r.z;
		}
		Ng_STL_AddTriangle(geom, p[0], p[1], p[2]);
	}

	Ng_Mesh* ngmesh = Ng_NewMesh();

	Ng_Meshing_Parameters mp;
	mp.uselocalh = (GetBoolValue(NetGenMesher::USELOCALH) ? 1 : 0);
	mp.maxh = GetFloatValue(NetGenMesher::MAXELEMSIZE);
	mp.minh = GetFloatValue(NetGenMesher::MINELEMSIZE);
	mp.grading = GetFloatValue(NetGenMesher::GRADING);
	mp.elementsperedge = GetFloatValue(NetGenMesher::ELEMPEREDGE);
	mp.elementspercurve = GetFloatValue(NetGenMesher::ELEMPERCURV);
	mp.optsteps_2d = GetIntValue(NetGenMesher::NROPT2D);
	mp.optsteps_3d = GetIntValue(NetGenMesher::NROPT3D);
	mp.second_order = (GetBoolValue(NetGenMesher::SECONDORDER) ? 1 : 0);
	mp.check_overlapping_boundary = 0;
	mp.closeedgeenable = 0;
	mp.closeedgefact = 1.0;
	mp.optsurfmeshenable = 1;
	mp.quad_dominated = (GetBoolValue(NetGenMesher::QUADMESH) ? 1 : 0);

	FSMesh* femesh = nullptr;
	try {
		Ng_Result ret = Ng_STL_InitSTLGeometry(geom);
		FSLogger::Write("Ng_STL_InitSTLGeometry returned %d\n", (int)ret);
		if (ret == NG_OK) { ret = Ng_STL_MakeEdges(geom, ngmesh, &mp); FSLogger::Write("Ng_STL_MakeEdges returned %d\n", (int)ret); }
		if (ret == NG_OK) { ret = Ng_STL_GenerateSurfaceMesh(geom, ngmesh, &mp); FSLogger::Write("Ng_STL_GenerateSurfaceMesh returned %d (maxh = %g, minh = %g)\n", (int)ret, mp.maxh, mp.minh); }

		if ((ret == NG_OK) && (Ng_GetNSE(ngmesh) > 0))
		{
			FSLogger::Write("Number of points = %d\n", Ng_GetNP(ngmesh));
			FSLogger::Write("Number of surface elements = %d\n", Ng_GetNSE(ngmesh));
			femesh = NGMeshToFEMesh(nullptr, (Mesh*)ngmesh, GetBoolValue(SECONDORDER));
		}
		else setErrorString("NetGen failed to generate the surface mesh.");
	}
	catch (...)
	{
		setErrorString("NetGen raised an exception while meshing the faces.");
	}

	Ng_DeleteMesh(ngmesh);
	Ng_Exit();
	return femesh;
}
#endif
