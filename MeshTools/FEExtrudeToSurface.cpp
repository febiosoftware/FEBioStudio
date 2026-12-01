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
#include "FEModifier.h"
#include "FEProjectAlongNormals.h"
#include <GeomLib/GObject.h>
#include <GeomLib/GGroup.h>
#include <MeshLib/MeshMetrics.h>
#include <MeshLib/FSMeshBuilder.h>
#include <algorithm>
#include <map>
#include <set>


FEExtrudeToSurface::FEExtrudeToSurface() : FEModifier("Project Nodes")
{
	AddIntParam(1, "divisions");
	AddDoubleParam(0.5, "edge snap tolerance", "Edge snap tolerance (fraction of average edge length)");
}

int degenerate_hex(int* n)
{
	// todo: add more checks for degenerate elements
	if ((n[0] == n[4]) && (n[3] == n[7]))
	{
		int n1 = n[1];
		n[0] = n[3];
		n[1] = n[2];
		n[2] = n[6];
		n[3] = n[4];
		n[4] = n1;
		n[5] = n[5];
		return FE_PENTA6;
	}
	return FE_HEX8;
}

bool is_degenerate_penta(int* n)
{
	for (int i=0; i<6; ++i)
	{
		for (int j=i+1; j<6; ++j)
		{
			if (n[i] == n[j]) return true;
		}
	}
	return false;
}

int degenerate_penta(int* n)
{
    // todo: add more checks for degenerate elements
    if ((n[0] == n[3]) && (n[1] == n[4]))
    {
        n[3] = n[5];
        return FE_TET4;
    }
    else if ((n[0] == n[3]) && (n[2] == n[5]))
    {
        n[3] = n[4];
        return FE_TET4;
    }
    else if ((n[1] == n[4]) && (n[2] == n[5]))
    {
        return FE_TET4;
    }
	else if (n[2] == n[5])
	{
		int m[6] = { n[0], n[1], n[2], n[3], n[4], n[5] };
		n[0] = m[0];
		n[1] = m[3];
		n[2] = m[4];
		n[3] = m[1];
		n[4] = m[2];
		return FE_PYRA5;
	}
	else if (n[0] == n[3])
	{
		int m[6] = { n[0], n[1], n[2], n[3], n[4], n[5] };
		n[0] = m[1];
		n[1] = m[4];
		n[2] = m[5];
		n[3] = m[2];
		n[4] = m[3];
		return FE_PYRA5;
	}
	else if (n[1] == n[4])
	{
		int m[6] = { n[0], n[1], n[2], n[3], n[4], n[5] };
		n[0] = m[0];
		n[1] = m[2];
		n[2] = m[5];
		n[3] = m[3];
		n[4] = m[1];
		return FE_PYRA5;
	}

    // assert that this is not a degenerate element
    assert(!is_degenerate_penta(n));

    return FE_PENTA6;
}

//-----------------------------------------------------------------------------
// Number of corner nodes of a face (we only consider corner nodes when looking at edges)
static int cornerCount(int nodes) { return ((nodes == 4) || (nodes == 8) || (nodes == 9)) ? 4 : 3; }

//-----------------------------------------------------------------------------
// Find the boundary of a surface, i.e. the edges that belong to only one face, and their nodes.
// Also returns the average length of the boundary edges.
static std::vector<int> FindBoundaryNodes(const std::vector<std::vector<int> >& faces, const std::vector<vec3d>& points,
	double& meanEdgeLength, std::vector<std::pair<int, int> >& boundaryEdges)
{
	std::map<std::pair<int, int>, int> edgeCount;
	for (const std::vector<int>& f : faces)
	{
		int nc = cornerCount((int)f.size());
		for (int j = 0; j < nc; ++j)
		{
			int a = f[j], b = f[(j + 1) % nc];
			if (a > b) std::swap(a, b);
			edgeCount[std::make_pair(a, b)]++;
		}
	}

	std::set<int> nodes;
	boundaryEdges.clear();
	double L = 0;
	for (const auto& e : edgeCount)
	{
		if (e.second == 1)
		{
			nodes.insert(e.first.first);
			nodes.insert(e.first.second);
			boundaryEdges.push_back(e.first);
			L += (points[e.first.first] - points[e.first.second]).Length();
		}
	}
	meanEdgeLength = (boundaryEdges.empty() ? 0.0 : L / boundaryEdges.size());
	return std::vector<int>(nodes.begin(), nodes.end());
}

//-----------------------------------------------------------------------------
// Distance from point p to the line segment (a,b)
static double PointSegmentDistance(const vec3d& p, const vec3d& a, const vec3d& b)
{
	vec3d ab = b - a;
	double L2 = ab * ab;
	double t = (L2 > 0 ? ((p - a) * ab) / L2 : 0.0);
	if (t < 0) t = 0; else if (t > 1) t = 1;
	return (p - (a + ab * t)).Length();
}

//-----------------------------------------------------------------------------
// If the edge of the target surface is very close to the edge of the source surface, the target surface edge is
// snapped onto the source surface edge. This is done for every node on the edge of the source surface that is
// closer than tol to the edge of the target surface; this node and the target surface point it would be extruded to
// then coincide, so the extrusion has no thickness there. (Doing this for all edge nodes, not just for those that are the
// closest to a target edge node, avoids a ragged edge where only some of the nodes would be snapped.)
// On return, snapped[i] is true for each snapped source node. Returns the number of snapped nodes.
static int SnapEdgeNodes(
	const std::vector<int>& srcBnd, const std::vector<vec3d>& srcPoints,
	const std::vector<std::pair<int, int> >& trgEdges, const std::vector<vec3d>& trgNodes,
	double tol, std::vector<bool>& snapped)
{
	int n = 0;
	for (int s : srcBnd)
	{
		for (const std::pair<int, int>& e : trgEdges)
		{
			if (PointSegmentDistance(srcPoints[s], trgNodes[e.first], trgNodes[e.second]) <= tol)
			{
				snapped[s] = true;
				n++;
				break;
			}
		}
	}
	return n;
}

//-----------------------------------------------------------------------------
// Build the extruded mesh by connecting each node of the source surface (i.e. all the faces of pm) to its
// target point, using ndiv layers. If flip is true, the source faces are reversed, which is needed to get
// positive element volumes when the target points lie on the negative side of the face normals.
// Faces whose nodes all coincide with their target points have no volume and are skipped (nflat counts them).
// The returned mesh still needs to be finalized by calling RebuildMesh.
static FSMesh* BuildExtrusion(FSMesh* pm, const std::vector<vec3d>& srcPoints, const std::vector<vec3d>& trgPoints, int ndiv, bool flip, int& nflat)
{
	int NN = pm->Nodes();
	int NF = pm->Faces();

	// count the number of new nodes to create. 
	// In theory, this should be NN * (ndiv + 1), however it is possible
	// that some source nodes coincide with target nodes, so we need to check for that.
	int newNodes = 0, sharedNodes = 0;
	std::vector<int> tag(NN, 0);
	for (int i = 0; i < NN; ++i)
	{
		vec3d pi = srcPoints[i];
		vec3d ti = trgPoints[i];
		if ((pi - ti).Length() < 1.0e-9)
		{
			// this node coincides so we only add it once
			newNodes++;
			sharedNodes++;
			tag[i] = 1;
		}
		else newNodes += ndiv + 1;
	}

	// find the faces that have no volume
	std::vector<bool> flat(NF, false);
	nflat = 0;
	for (int i = 0; i < NF; ++i)
	{
		FSFace& f = pm->Face(i);
		int nc = cornerCount(f.Nodes());
		bool b = true;
		for (int j = 0; j < nc; ++j) if (tag[f.n[j]] == 0) { b = false; break; }
		flat[i] = b;
		if (b) nflat++;
	}
	int NE = (NF - nflat) * ndiv;
	if (NE <= 0) return nullptr;

	// allocate mesh
	FSMesh* newMesh = new FSMesh;
	newMesh->Create(newNodes, NE);

	// create new nodes
	std::vector<int> ids(NN, -1);
	newNodes = 0;

	// first layer
	for (int i = 0; i < NN; ++i)
	{
		vec3d r = srcPoints[i];
		newMesh->Node(newNodes++).pos(r);
		ids[i] = i;
	}

	// next layers
	for (int l = 1; l <= ndiv; ++l)
	{
		double s = double(l) / double(ndiv);
		for (int i = 0; i < NN; ++i)
		{
			if (tag[i] == 0)
			{
				vec3d r = srcPoints[i] * (1 - s) + trgPoints[i] * s;
				newMesh->Node(newNodes++).pos(r);
			}
		}
	}

	// build elements
	std::vector<int> id2(NN, -1);
	newNodes = NN;
	int ne = 0;
	for (int l = 0; l < ndiv; ++l)
	{
		// update id list
		for (int i = 0; i < NN; ++i)
		{
			if (tag[i] == 0) id2[i] = newNodes++;
			else id2[i] = ids[i];
		}

		for (int i = 0; i < NF; ++i)
		{
			if (flat[i]) continue;

			FSFace& f = pm->Face(i);

			// get the face nodes (reversed if requested)
			int fn[4] = { f.n[0], f.n[1], f.n[2], f.n[3] };
			if (flip)
			{
				if (f.Type() == FE_FACE_QUAD4) std::swap(fn[1], fn[3]);
				else std::swap(fn[1], fn[2]);
			}

			if (f.Type() == FE_FACE_QUAD4)
			{
				int n[8] = { 0 };
				FSElement& el = newMesh->Element(ne++);
				el.m_gid = 0;

				// get the 8 nodes
				n[0] = ids[fn[0]];
				n[1] = ids[fn[1]];
				n[2] = ids[fn[2]];
				n[3] = ids[fn[3]];
				n[4] = id2[fn[0]];
				n[5] = id2[fn[1]];
				n[6] = id2[fn[2]];
				n[7] = id2[fn[3]];

				// it's possible that we have a degenerate elements, so let's check
				int elemType = degenerate_hex(n);
				assert(elemType != -1);
				el.SetType(elemType);
				for (int k = 0; k < el.Nodes(); ++k) el.m_node[k] = n[k];
			}
			else if (f.Type() == FE_FACE_TRI3)
			{
				int n[6] = { 0 };
				FSElement& el = newMesh->Element(ne++);
				el.SetType(FE_PENTA6);
				el.m_gid = 0;
				n[0] = ids[fn[0]];
				n[1] = ids[fn[1]];
				n[2] = ids[fn[2]];

				n[3] = id2[fn[0]];
				n[4] = id2[fn[1]];
				n[5] = id2[fn[2]];

				// it's possible that we have a degenerate elements, so let's check
				int elemType = degenerate_penta(n);
				assert(elemType != -1);
				el.SetType(elemType);
				for (int k = 0; k < el.Nodes(); ++k) el.m_node[k] = n[k];
			}
			else
			{
				assert(false); // unsupported face type
				FSElement& el = newMesh->Element(ne++);
				el.SetType(FE_PENTA6);
				el.m_gid = 0;
				for (int k = 0; k < 6; ++k) el.m_node[k] = 0;
			}
		}

		ids = id2;
	}

	return newMesh;
}

//-----------------------------------------------------------------------------
// The closest intersection of a normal with the target surface is not necessarily the right one (e.g. at the
// edge of a surface, where the normal may miss the nearby part of the target and hit a far away part instead).
// Such projections show up as distances that are very different from those of the surrounding nodes. 
// This function flags the projected distances that differ from the median of the nodes within 3 rings by more than
// max(median, 3 * mean edge length) as not found, so they can be recovered from their neighbors instead.
// Returns the number of rejected nodes.
static int RejectDistanceOutliers(const std::vector<std::vector<int> >& nbr, double meanEdgeLength, const std::vector<double>& dist, std::vector<bool>& found)
{
	const int NN = (int)found.size();
	std::vector<int> stamp(NN, -1);
	std::vector<double> q;
	std::vector<int> ring, next;
	int nrej = 0;
	for (int pass = 0; pass < 2; ++pass)
	{
		for (int i = 0; i < NN; ++i)
		{
			if (!found[i]) continue;

			// collect the distances of all the projected nodes within 3 rings
			q.clear();
			stamp[i] = i + pass * NN;
			ring.assign(1, i);
			for (int r = 0; r < 3; ++r)
			{
				next.clear();
				for (int a : ring)
				{
					for (int b : nbr[a])
					{
						if (stamp[b] == i + pass * NN) continue;
						stamp[b] = i + pass * NN;
						next.push_back(b);
						if (found[b]) q.push_back(dist[b]);
					}
				}
				ring.swap(next);
			}
			if (q.size() < 3) continue;

			size_t m = q.size() / 2;
			std::nth_element(q.begin(), q.begin() + m, q.end());
			double med = q[m];
			if (fabs(dist[i] - med) > std::max(med, 3.0 * meanEdgeLength))
			{
				found[i] = false;
				nrej++;
			}
		}
	}
	return nrej;
}

//-----------------------------------------------------------------------------
// If a projected distance is much longer than the shortest distance to the target surface, then the normal runs
// (almost) parallel to the target surface, so the point where it eventually hits the target says little about the
// gap between the surfaces. This happens for instance near the edge of the source surface, where the normals bend
// sideways. These projections are flagged as not found, so they can be recovered from the surrounding nodes.
// If this would flag most of the nodes, then the normals are simply not perpendicular to the target surface
// anywhere (which is legitimate), and nothing is rejected.
// Returns the number of rejected nodes.
static int RejectGrazingProjections(const std::vector<double>& dist, const std::vector<double>& gap, double meanEdgeLength, std::vector<bool>& found)
{
	const double R = 2.0;
	std::vector<int> bad;
	int nfound = 0;
	for (int i = 0; i < (int)found.size(); ++i)
	{
		if (!found[i]) continue;
		nfound++;
		if (dist[i] > R * std::max(gap[i], 0.25 * meanEdgeLength)) bad.push_back(i);
	}
	if (2 * bad.size() > (size_t)nfound) return 0;
	for (int i : bad) found[i] = false;
	return (int)bad.size();
}

//-----------------------------------------------------------------------------
// Count the elements that have a negative (or zero) Jacobian
static int CountInvalidElements(FSMesh* mesh)
{
	int n = 0;
	for (int i = 0; i < mesh->Elements(); ++i)
	{
		FSElement& el = mesh->Element(i);
		if (el.IsSolid() && (FEMeshMetrics::SolidJacobian(*mesh, el) <= 0.0)) n++;
	}
	return n;
}

//-----------------------------------------------------------------------------
FSMesh* FEExtrudeToSurface::Apply(GObject* po, FESelection* pg)
{
	if ((pg == nullptr) || (po == nullptr)) return nullptr;

	FSMesh* pm = po->GetFEMesh();
	if (pm == nullptr) return nullptr;

	GFaceSelection* pfs = dynamic_cast<GFaceSelection*>(pg);
	if ((pfs == nullptr) || (pfs->Size() == 0)) return nullptr;

	// This tool extrudes the faces of the entire mesh of the object, so it only works as intended
	// if the object represents a surface (e.g. a shell mesh) and not a solid. Issue a warning if not.
	for (int i = 0; i < pm->Elements(); ++i)
	{
		if (pm->Element(i).IsSolid())
		{
			error("Warning: Extrude To Surface only works properly when extruding from a part that represents a surface, not a solid. "
				"Extract the surface you want to extrude first.");
			break;
		}
	}

	// make sure all faces belong to the same object
	GObject* pgObj = dynamic_cast<GObject*>(pfs->Face(0)->Object());
	for (int i= 1; i < pfs->Size(); ++i)
	{
		GFace* pf = pfs->Face(i);
		if (pf == nullptr) return nullptr;
		if (pf->Object() != pgObj) return nullptr;
	}

	FSMesh* pgMesh = pgObj->GetFEMesh();
	if (pgMesh == nullptr) return nullptr;
	pgMesh->TagAllNodes(0);
	std::vector<int> FLT(pgObj->Faces(), 0);
	for (int i = 0; i < pfs->Size(); ++i)
	{
		GFace* pf = pfs->Face(i);
		FLT[pf->GetLocalID()] = 1;
	}

	int trgFaces = 0;
	for (int i = 0; i < pgMesh->Faces(); ++i)
	{
		FSFace& f = pgMesh->Face(i);
		if (FLT[f.m_gid] == 1)
		{
			trgFaces++;
			for (int j = 0; j < f.Nodes(); ++j)
			{
				int nid = f.n[j];
				FSNode& node = pgMesh->Node(nid);
				node.m_ntag = 1; // tag the node
			}
		}
	}

	Transform& T1 = pgObj->GetTransform();
	Transform& T2 = po->GetTransform();
	std::vector<vec3d> trgPoints;
	for (int i = 0; i < pgMesh->Nodes(); ++i)
	{
		FSNode& node = pgMesh->Node(i);
		if (node.m_ntag == 1)
		{
			vec3d r = T1.LocalToGlobal(node.r);
			r = T2.GlobalToLocal(r);
			trgPoints.push_back(r);
		}
	}

	int ndiv = GetIntValue(0);
	if (ndiv < 1) ndiv = 1;

	double snapTol = GetFloatValue(1);

	int NN = pm->Nodes();
	int NF = pm->Faces();

	std::vector<vec3d> srcPoints;
	for (int i = 0; i < NN; ++i)
	{
		FSNode& node = pm->Node(i);
		srcPoints.push_back(node.r);
	}

	FSMesh* newMesh = nullptr;
	int nflat = 0;

	if ((trgPoints.size() == NN) && (trgFaces == NF))
	{
		// The source and target surfaces are topologically equivalent, so the nodes are matched one-to-one.
		newMesh = BuildExtrusion(pm, srcPoints, trgPoints, ndiv, false, nflat);
		if (newMesh == nullptr) return nullptr;
	}
	else
	{
		// The surfaces are not topologically equivalent. In that case, we find the target point of each source
		// node by projecting the node along its local normal onto the target surface. This is equivalent to
		// extruding the source faces along the local normal with a nodal distance map (see Extrude map tool),
		// where the distance is the result of the normal projection.

		// calculate the local normal at each source node (same as FEExtrudeFaces)
		std::vector<vec3d> nrm(NN, vec3d(0, 0, 0));
		for (int i = 0; i < NF; ++i)
		{
			FSFace& f = pm->Face(i);
			vec3d Nf = pm->FaceNormal(f);
			for (int j = 0; j < f.Nodes(); ++j) nrm[f.n[j]] += Nf;
		}
		for (int i = 0; i < NN; ++i) nrm[i].Normalize();

		// get the target surface (nodes and facets), in the local coordinates of the source object
		std::vector<vec3d> trgNodes(pgMesh->Nodes());
		for (int i = 0; i < pgMesh->Nodes(); ++i)
		{
			vec3d r = T1.LocalToGlobal(pgMesh->Node(i).r);
			trgNodes[i] = T2.GlobalToLocal(r);
		}

		std::vector<std::vector<int> > trgFaceList;
		for (int i = 0; i < pgMesh->Faces(); ++i)
		{
			FSFace& f = pgMesh->Face(i);
			if (FLT[f.m_gid] == 1) trgFaceList.push_back(std::vector<int>(f.n, f.n + f.Nodes()));
		}

		std::vector<std::vector<int> > srcFaceList;
		for (int i = 0; i < NF; ++i)
		{
			FSFace& f = pm->Face(i);
			srcFaceList.push_back(std::vector<int>(f.n, f.n + f.Nodes()));
		}

		// If the edges of the two surfaces are very close, we snap the nodes on the edge of the target surface
		// onto the closest nodes on the edge of the source surface (instead of projecting the source edge nodes
		// onto the target). This is independent of the extrusion direction.
		std::vector<bool> snapped(NN, false);
		int nsnapped = 0;
		if (snapTol > 0)
		{
			double srcEdge = 0, trgEdge = 0;
			std::vector<std::pair<int, int> > srcBndEdges, trgBndEdges;
			std::vector<int> srcBnd = FindBoundaryNodes(srcFaceList, srcPoints, srcEdge, srcBndEdges);
			FindBoundaryNodes(trgFaceList, trgNodes, trgEdge, trgBndEdges);
			nsnapped = SnapEdgeNodes(srcBnd, srcPoints, trgBndEdges, trgNodes, snapTol * srcEdge, snapped);
		}

		// nodal neighbors (used to find the distance of nodes that can't be projected)
		std::vector<std::vector<int> > nbr(NN);
		for (int i = 0; i < NF; ++i)
		{
			FSFace& f = pm->Face(i);
			int nc = cornerCount(f.Nodes());
			for (int j = 0; j < nc; ++j)
			{
				int n0 = f.n[j], n1 = f.n[(j + 1) % nc];
				nbr[n0].push_back(n1);
				nbr[n1].push_back(n0);
			}
		}
		for (auto& v : nbr)
		{
			std::sort(v.begin(), v.end());
			v.erase(std::unique(v.begin(), v.end()), v.end());
		}

		// mean edge length of the source surface
		double meanEdge = 0; int nedges = 0;
		for (int i = 0; i < NN; ++i)
		{
			for (int j : nbr[i])
			{
				if (j > i) { meanEdge += (srcPoints[i] - srcPoints[j]).Length(); nedges++; }
			}
		}
		if (nedges > 0) meanEdge /= nedges;

		// the shortest distance from each source node to the target surface (used to validate the projections)
		std::vector<vec3d> closest;
		ClosestPointsOnSurface(srcPoints, trgNodes, trgFaceList, closest);
		std::vector<double> gap(NN);
		for (int i = 0; i < NN; ++i) gap[i] = (closest[i] - srcPoints[i]).Length();

		// We extrude all nodes in one consistent direction: either along the face normals, or against them.
		// For each, we build the mesh and count the elements with a negative Jacobian, and then
		// pick the direction that gives the valid mesh.
		struct Candidate
		{
			FSMesh* mesh = nullptr;
			int invalid = 0;	// number of elements with negative Jacobian
			int unprojected = 0;	// number of nodes that could not be projected (or were rejected)
			int rejected = 0;	// number of projections that were rejected as outliers
			int grazing = 0;	// number of projections that were rejected because the normal grazes the target surface
			int nflat = 0;
		};
		Candidate cand[2];

		for (int k = 0; k < 2; ++k)
		{
			double sgn = (k == 0 ? 1.0 : -1.0);

			std::vector<vec3d> dir(NN);
			for (int i = 0; i < NN; ++i) dir[i] = nrm[i] * sgn;

			// project the source nodes onto the target surface
			std::vector<double> dist;
			std::vector<bool> found;
			std::vector<double> cosHit;
			ProjectPointsAlongNormals(srcPoints, dir, trgNodes, trgFaceList, dist, found, cosHit);

			// reject the projections that are inconsistent with the surrounding nodes
			cand[k].rejected = RejectDistanceOutliers(nbr, meanEdge, dist, found);

			// reject the projections where the normal grazes the target surface
			cand[k].grazing = RejectGrazingProjections(dist, gap, meanEdge, found);

			// the snapped nodes have no thickness
			for (int i = 0; i < NN; ++i)
			{
				if (snapped[i]) { dist[i] = 0.0; found[i] = true; }
			}

			int nfail = 0;
			for (int i = 0; i < NN; ++i) if (!found[i]) nfail++;
			cand[k].unprojected = nfail;

			// Nodes that could not be projected (e.g. nodes near the edge of the source surface whose normal
			// misses the target) get the average distance of their neighbors. This is propagated inwards from the
			// nodes that were successfully projected.
			std::vector<bool> fixedDist = found;
			int nleft = nfail;
			while (nleft > 0)
			{
				std::vector<int> idx;
				std::vector<double> val;
				for (int i = 0; i < NN; ++i)
				{
					if (found[i]) continue;
					double sum = 0; int cnt = 0;
					for (int j : nbr[i]) if (found[j]) { sum += dist[j]; cnt++; }
					if (cnt > 0) { idx.push_back(i); val.push_back(sum / cnt); }
				}
				if (idx.empty()) break; // remaining nodes are not connected to any projected node

				// (update after the sweep so the result does not depend on the node ordering)
				for (size_t m = 0; m < idx.size(); ++m)
				{
					dist[idx[m]] = val[m];
					found[idx[m]] = true;
				}
				nleft -= (int)idx.size();
			}
			if (nleft > 0) continue; // this direction can't be used

			// The above propagates the nearest known distances, but does not interpolate. To get a smooth transition
			// (e.g. between the collapsed edge of the surface and the nodes in the interior that could be projected)
			// we now relax the recovered distances towards the average of their neighbors, while the distances that were
			// projected stay fixed (harmonic interpolation).
			if (nfail > 0)
			{
				std::vector<int> freeNodes;
				for (int i = 0; i < NN; ++i) if (!fixedDist[i] && !nbr[i].empty()) freeNodes.push_back(i);
				for (int iter = 0; iter < 500; ++iter)
				{
					double maxChange = 0;
					for (int i : freeNodes)
					{
						double sum = 0;
						for (int j : nbr[i]) sum += dist[j];
						double v = sum / nbr[i].size();
						maxChange = std::max(maxChange, fabs(v - dist[i]));
						dist[i] = v;
					}
					if (maxChange < 1e-6 * meanEdge) break;
				}
			}

			// Finally, remove the isolated spikes in the thickness: nodes whose distance deviates from the average of
			// their neighbors by more than a fraction of the edge length are pulled towards that average. The collapsed
			// (snapped) nodes stay where they are.
			{
				const double thres = 0.3 * meanEdge;
				for (int iter = 0; iter < 20; ++iter)
				{
					std::vector<double> nd = dist;
					int nchg = 0;
					for (int i = 0; i < NN; ++i)
					{
						if (snapped[i] || nbr[i].empty()) continue;
						double sum = 0;
						for (int j : nbr[i]) sum += dist[j];
						double avg = sum / nbr[i].size();
						double r = dist[i] - avg;
						if (fabs(r) > thres) { nd[i] = dist[i] - 0.5 * (r - (r > 0 ? thres : -thres)) - 0.0; nchg++; }
					}
					dist = nd;
					if (nchg == 0) break;
				}
			}

			// the target point is the source node displaced along the extrusion direction by the projected distance
			std::vector<vec3d> pts(NN);
			for (int i = 0; i < NN; ++i) pts[i] = srcPoints[i] + dir[i] * dist[i];

			cand[k].mesh = BuildExtrusion(pm, srcPoints, pts, ndiv, (k == 1), cand[k].nflat);
			if (cand[k].mesh) cand[k].invalid = CountInvalidElements(cand[k].mesh);
		}

		// pick the best direction: no invalid elements if possible, and otherwise the fewest
		// (the outward direction wins ties)
		int best = -1;
		for (int k = 0; k < 2; ++k)
		{
			if (cand[k].mesh == nullptr) continue;
			if (best < 0) { best = k; continue; }
			const Candidate& a = cand[k];
			const Candidate& b = cand[best];
			if ((a.invalid < b.invalid) || ((a.invalid == b.invalid) && (a.unprojected < b.unprojected))) best = k;
		}

		if (best < 0)
		{
			error("The source and target surfaces are not topologically equivalent, and the normal projection failed. "
				"Could not find the target surface along the normals of the source surface.");
			for (int k = 0; k < 2; ++k) delete cand[k].mesh;
			return nullptr;
		}

		for (int k = 0; k < 2; ++k) if (k != best) delete cand[k].mesh;
		newMesh = cand[best].mesh;
		nflat = cand[best].nflat;

		// report what was done
		error(std::string("The source and target surfaces are not topologically equivalent, so the nodes were projected along the normals. ") +
			(best == 0 ? "The extrusion is along the face normals." : "The extrusion is against the face normals (the source faces were reversed)."));
		if (nsnapped > 0)
		{
			error("The edge of the target surface is close to the edge of the source surface, and was snapped onto " + std::to_string(nsnapped) + " nodes on the edge of the source surface.");
		}
		if (cand[best].unprojected > 0)
		{
			error("Warning: the normal projection failed or was rejected for " + std::to_string(cand[best].unprojected) + " of " + std::to_string(NN) +
				" nodes (" + std::to_string(cand[best].rejected) + " because the distance was inconsistent with neighboring nodes, and " +
				std::to_string(cand[best].grazing) + " because the normal runs almost parallel to the target surface). "
				"Their extrusion distance was interpolated from neighboring nodes.");
		}
		if (cand[best].invalid > 0)
		{
			error("Warning: " + std::to_string(cand[best].invalid) + " of the new elements have a negative Jacobian. "
				"Neither extrusion direction produced a valid mesh.");
		}
	}

	newMesh->RebuildMesh(30.0);

	// faces without volume were skipped, which may have left some nodes unused
	if (nflat > 0)
	{
		FSMeshBuilder meshBuilder(*newMesh);
		meshBuilder.RemoveIsolatedNodes();
	}

	return newMesh;
}
