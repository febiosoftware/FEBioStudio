#include <gtest/gtest.h>
#include <MeshLib/FSMesh.h>
#include <MeshTools/FESplitModifier.h>

// Builds a single-layer mesh that contains one hex8 and two penta6 elements, 
// i.e. an extruded quad-dominant mesh: a unit square (hex) next to a unit square that was split in two triangles (pentas).
static FSMesh* buildHexPentaMesh()
{
	// bottom layer (z = 0): nodes 0-5, top layer (z = 1): nodes 6-11
	const double x[6] = { 0, 1, 1, 0, 2, 2 };
	const double y[6] = { 0, 0, 1, 1, 0, 1 };

	FSMesh* pm = new FSMesh;
	pm->Create(12, 3);
	for (int i = 0; i < 6; ++i)
	{
		pm->Node(i    ).r = vec3d(x[i], y[i], 0.0);
		pm->Node(i + 6).r = vec3d(x[i], y[i], 1.0);
	}

	FSElement& e0 = pm->Element(0);
	e0.SetType(FE_HEX8);
	const int h[8] = { 0, 1, 2, 3, 6, 7, 8, 9 };
	for (int i = 0; i < 8; ++i) e0.m_node[i] = h[i];

	FSElement& e1 = pm->Element(1);
	e1.SetType(FE_PENTA6);
	const int p1[6] = { 1, 4, 5, 7, 10, 11 };
	for (int i = 0; i < 6; ++i) e1.m_node[i] = p1[i];

	FSElement& e2 = pm->Element(2);
	e2.SetType(FE_PENTA6);
	const int p2[6] = { 1, 5, 2, 7, 11, 8 };
	for (int i = 0; i < 6; ++i) e2.m_node[i] = p2[i];

	pm->RebuildMesh();
	return pm;
}

TEST(Hex2DSplitTests, HexAndPenta)
{
	FSMesh* pm = buildHexPentaMesh();
	ASSERT_EQ(pm->Elements(), 3);

	FEHex2DSplitModifier mod;
	FSMesh* pn = mod.Apply(pm);
	ASSERT_NE(pn, nullptr);

	// each element is split in four
	EXPECT_EQ(pn->Elements(), 12);

	// nodes: 12 original + 8 edges per layer (16) + 2 face centers for the hex
	EXPECT_EQ(pn->Nodes(), 30);

	int nhex = 0, npenta = 0;
	for (int i = 0; i < pn->Elements(); ++i)
	{
		FSElement& el = pn->Element(i);
		if (el.IsType(FE_HEX8)) nhex++;
		if (el.IsType(FE_PENTA6)) npenta++;
	}
	EXPECT_EQ(nhex, 4);
	EXPECT_EQ(npenta, 8);

	delete pn;
	delete pm;
}

TEST(Hex2DSplitTests, RejectsOtherElementTypes)
{
	FSMesh* pm = new FSMesh;
	pm->Create(4, 1);
	pm->Node(0).r = vec3d(0, 0, 0);
	pm->Node(1).r = vec3d(1, 0, 0);
	pm->Node(2).r = vec3d(0, 1, 0);
	pm->Node(3).r = vec3d(0, 0, 1);
	FSElement& el = pm->Element(0);
	el.SetType(FE_TET4);
	for (int i = 0; i < 4; ++i) el.m_node[i] = i;
	pm->RebuildMesh();

	FEHex2DSplitModifier mod;
	EXPECT_EQ(mod.Apply(pm), nullptr);

	delete pm;
}
