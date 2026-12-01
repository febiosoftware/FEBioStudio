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
#pragma once
#include <FECore/vec3d.h>
#include <vector>

// Project points along given directions onto a target surface, using FEBio's FENormalProjection.
//
// pts       : the points to project
// dir       : the (unit) direction of the ray for each point (same size as pts)
// trgNodes  : the nodal positions of the target surface
// trgFaces  : the target facets. Each entry lists the indices (into trgNodes) of one facet.
//             Supported facet sizes are 3, 4, 6, 7, 8, 9 nodes.
// dist      : (output) the distance from pts[i] to the target surface measured along dir[i]. Only
//             intersection is the closest one along the ray, and it is only accepted if it is in front
//             of the point (distance >= 0).
// found     : (output) found[i] is true if pts[i] could be projected onto the surface.
// cosHit    : (output) for the projected points, the absolute value of the cosine of the angle between the ray
//             and the normal of the target facet that was hit. A small value means that the ray grazes the
//             target surface, which makes the projected distance unreliable.
//
// FENormalProjection only accepts facets whose normal opposes the ray direction. Since the orientation
// of the target facets is not known a priori, the points are projected on both the surface and its inverse.
//
// Returns the number of points that could NOT be projected.
int ProjectPointsAlongNormals(
	const std::vector<vec3d>& pts,
	const std::vector<vec3d>& dir,
	const std::vector<vec3d>& trgNodes,
	const std::vector<std::vector<int> >& trgFaces,
	std::vector<double>& dist,
	std::vector<bool>& found,
	std::vector<double>& cosHit);

// Find the closest point on a target surface (given the same way as above) for each of the given points.
// Only the corner nodes of the facets are used (quads are split into two triangles).
void ClosestPointsOnSurface(
	const std::vector<vec3d>& pts,
	const std::vector<vec3d>& trgNodes,
	const std::vector<std::vector<int> >& trgFaces,
	std::vector<vec3d>& closest);
