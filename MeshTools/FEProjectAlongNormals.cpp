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
#include "stdafx.h"
#include "FEProjectAlongNormals.h"
#include <FECore/FEModel.h>
#include <FECore/FEMesh.h>
#include <FECore/FEFacetSet.h>
#include <FECore/FESurface.h>
#include <FECore/FENormalProjection.h>
#include <algorithm>

int ProjectPointsAlongNormals(
	const std::vector<vec3d>& pts,
	const std::vector<vec3d>& dir,
	const std::vector<vec3d>& trgNodes,
	const std::vector<std::vector<int> >& trgFaces,
	std::vector<double>& dist,
	std::vector<bool>& found,
	std::vector<double>& cosHit)
{
	const int NP = (int)pts.size();
	dist.assign(NP, -1.0);
	found.assign(NP, false);
	cosHit.assign(NP, 0.0);
	if ((NP == 0) || (dir.size() != pts.size()) || trgNodes.empty() || trgFaces.empty()) return NP;

	// make sure all facets are valid (and can be inverted)
	const int NF = (int)trgFaces.size();
	for (int i = 0; i < NF; ++i)
	{
		int n = (int)trgFaces[i].size();
		if ((n != 3) && (n != 4) && (n != 6) && (n != 7) && (n != 8) && (n != 9)) return NP;
		for (int j = 0; j < n; ++j)
		{
			int m = trgFaces[i][j];
			if ((m < 0) || (m >= (int)trgNodes.size())) return NP;
		}
	}

	// Build a minimal FECore mesh that contains the target surface nodes
	FEModel fem;
	FEMesh& mesh = fem.GetMesh();
	mesh.CreateNodes((int)trgNodes.size());
	for (int i = 0; i < (int)trgNodes.size(); ++i)
	{
		FENode& node = mesh.Node(i);
		node.m_r0 = node.m_rt = trgNodes[i];
	}

	// create the target surface
	FEFacetSet fset(&fem);
	fset.Create(NF);
	for (int i = 0; i < NF; ++i)
	{
		FEFacetSet::FACET& f = fset.Face(i);
		f.ntype = (int)trgFaces[i].size();
		for (int j = 0; j < f.ntype; ++j) f.node[j] = trgFaces[i][j];
	}

	FESurface surf(&fem);
	surf.Create(fset);
	surf.InitSurface(); // (we don't need the full Init, since the surface is not attached to any solid elements)

	// The search radius needs to be large enough so that all points are within reach of the octree,
	// so we set it to the diagonal of the box that encloses the points and the target.
	vec3d rmin = trgNodes[0], rmax = trgNodes[0];
	auto expand = [&](const vec3d& r) {
		rmin.x = std::min(rmin.x, r.x); rmax.x = std::max(rmax.x, r.x);
		rmin.y = std::min(rmin.y, r.y); rmax.y = std::max(rmax.y, r.y);
		rmin.z = std::min(rmin.z, r.z); rmax.z = std::max(rmax.z, r.z);
	};
	for (const vec3d& r : trgNodes) expand(r);
	for (const vec3d& r : pts) expand(r);
	double rad = (rmax - rmin).Length();
	if (rad <= 0) rad = 1.0;

	// Only intersections in front of the point (in the direction of the ray) are accepted, so that all
	// points are projected in a consistent direction. A small negative gap is tolerated for points that
	// already lie on the surface.
	const double gtol = 1e-6 * rad;

	// FENormalProjection only finds facets whose normal opposes the ray direction. Since the orientation
	// of the target facets is not known, we project on the surface and on the inverted surface, and for
	// each point we keep the closest valid intersection.
	for (int pass = 0; pass < 2; ++pass)
	{
		if (pass == 1) surf.Invert();

		FENormalProjection proj(surf);
		proj.SetTolerance(1e-3);
		proj.SetSearchRadius(rad);
		proj.Init();

		for (int i = 0; i < NP; ++i)
		{
			double rs[2] = { 0, 0 };
			// Project2 returns the intersection with the smallest gap (in absolute value), which is the closest
			// intersection. (Project3 returns the one with the largest gap, which for a surface that is crossed
			// several times by the ray would be the farthest one.)
			FESurfaceElement* pe = proj.Project2(pts[i], dir[i], rs);
			if (pe)
			{
				vec3d q = surf.Position(*pe, rs[0], rs[1]);
				double g = (q - pts[i]) * dir[i];
				if (g >= -gtol)
				{
					if (g < 0) g = 0;
					if (!found[i] || (g < dist[i]))
					{
						dist[i] = g;
						found[i] = true;

						// cosine of the angle between the ray and the facet normal
						vec3d y0 = mesh.Node(pe->m_node[0]).m_rt;
						vec3d y1 = mesh.Node(pe->m_node[1]).m_rt;
						vec3d y2 = mesh.Node(pe->m_node[2]).m_rt;
						vec3d m = (y1 - y0) ^ (y2 - y0);
						m.unit();
						cosHit[i] = fabs(m * dir[i]);
					}
				}
			}
		}
	}

	int nfail = 0;
	for (int i = 0; i < NP; ++i) if (!found[i]) nfail++;
	return nfail;
}

//-----------------------------------------------------------------------------
// closest point on triangle (a,b,c) to point p
static vec3d ClosestPointOnTriangle(const vec3d& p, const vec3d& a, const vec3d& b, const vec3d& c)
{
	vec3d ab = b - a, ac = c - a, ap = p - a;
	double d1 = ab * ap, d2 = ac * ap;
	if ((d1 <= 0) && (d2 <= 0)) return a;

	vec3d bp = p - b;
	double d3 = ab * bp, d4 = ac * bp;
	if ((d3 >= 0) && (d4 <= d3)) return b;

	double vc = d1 * d4 - d3 * d2;
	if ((vc <= 0) && (d1 >= 0) && (d3 <= 0)) return a + ab * (d1 / (d1 - d3));

	vec3d cp = p - c;
	double d5 = ab * cp, d6 = ac * cp;
	if ((d6 >= 0) && (d5 <= d6)) return c;

	double vb = d5 * d2 - d1 * d6;
	if ((vb <= 0) && (d2 >= 0) && (d6 <= 0)) return a + ac * (d2 / (d2 - d6));

	double va = d3 * d6 - d5 * d4;
	if ((va <= 0) && ((d4 - d3) >= 0) && ((d5 - d6) >= 0))
	{
		double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
		return b + (c - b) * w;
	}

	double denom = 1.0 / (va + vb + vc);
	double v = vb * denom, w = vc * denom;
	return a + ab * v + ac * w;
}

//-----------------------------------------------------------------------------
void ClosestPointsOnSurface(
	const std::vector<vec3d>& pts,
	const std::vector<vec3d>& trgNodes,
	const std::vector<std::vector<int> >& trgFaces,
	std::vector<vec3d>& closest)
{
	closest = pts;

	// split the target facets in triangles
	struct Tri { int n[3]; vec3d bmin, bmax; };
	std::vector<Tri> tris;
	for (const std::vector<int>& f : trgFaces)
	{
		int nn = (int)f.size();
		if (nn < 3) continue;
		bool quad = ((nn == 4) || (nn == 8) || (nn == 9));
		for (int k = 0; k < (quad ? 2 : 1); ++k)
		{
			Tri t;
			t.n[0] = f[0];
			t.n[1] = f[k == 0 ? 1 : 2];
			t.n[2] = f[k == 0 ? 2 : 3];
			t.bmin = t.bmax = trgNodes[t.n[0]];
			for (int j = 1; j < 3; ++j)
			{
				const vec3d& r = trgNodes[t.n[j]];
				t.bmin.x = std::min(t.bmin.x, r.x); t.bmax.x = std::max(t.bmax.x, r.x);
				t.bmin.y = std::min(t.bmin.y, r.y); t.bmax.y = std::max(t.bmax.y, r.y);
				t.bmin.z = std::min(t.bmin.z, r.z); t.bmax.z = std::max(t.bmax.z, r.z);
			}
			tris.push_back(t);
		}
	}
	if (tris.empty()) return;

	const int NP = (int)pts.size();
#pragma omp parallel for
	for (int i = 0; i < NP; ++i)
	{
		const vec3d& p = pts[i];
		double best = 1e99;
		vec3d bestPoint = p;
		for (const Tri& t : tris)
		{
			// squared distance to the bounding box of the triangle (quick rejection)
			double dx = std::max(std::max(t.bmin.x - p.x, 0.0), p.x - t.bmax.x);
			double dy = std::max(std::max(t.bmin.y - p.y, 0.0), p.y - t.bmax.y);
			double dz = std::max(std::max(t.bmin.z - p.z, 0.0), p.z - t.bmax.z);
			if (dx * dx + dy * dy + dz * dz >= best) continue;

			vec3d q = ClosestPointOnTriangle(p, trgNodes[t.n[0]], trgNodes[t.n[1]], trgNodes[t.n[2]]);
			double d2 = (q - p).norm2();
			if (d2 < best) { best = d2; bestPoint = q; }
		}
		closest[i] = bestPoint;
	}
}
