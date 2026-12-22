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
#include "PairTrianglesToQuadsTool.h"
#include "ModelDocument.h"
#include "MainWindow.h"
#include "Commands.h"
#include <GeomLib/GModel.h>
#include <GeomLib/GMeshObject.h>
#include <MeshTools/FacePatch.h>
#include <MeshLib/FSMesh.h>
#include <MeshTools/FESelection.h>
#include <QApplication>
#include <QMessageBox>

CPairTrianglesToQuadsTool::CPairTrianglesToQuadsTool(CMainWindow* wnd) : CBasicTool(wnd, "Pair Triangles to Quads", HAS_APPLY_BUTTON)
{
	SetApplyButtonText("Convert");
	SetInfo("Select one or more faces of an object, then press Convert. "
		"The triangulation of the selected faces is converted to a quad-dominant shell mesh by merging "
		"pairs of adjacent triangles into well-shaped quads. Triangles that cannot be paired are kept. "
		"The result is added as a new shell object.");
}

bool CPairTrianglesToQuadsTool::OnApply()
{
	CModelDocument* doc = GetMainWindow()->GetModelDocument();
	if ((doc == nullptr) || !doc->IsValid())
	{
		SetErrorString("No valid model document.");
		return false;
	}

	GObject* po = GetActiveObject();
	if (po == nullptr)
	{
		SetErrorString("You need to select an object.");
		return false;
	}

	// The faces can be selected as geometry surfaces (GFace) or as mesh faces
	FESelection* cursel = doc->GetCurrentSelection();
	GFaceSelection* sel = dynamic_cast<GFaceSelection*>(cursel);
	FEFaceSelection* fsel = dynamic_cast<FEFaceSelection*>(cursel);
	if (((sel == nullptr) || (sel->Count() == 0)) && ((fsel == nullptr) || (fsel->Count() == 0)))
	{
		SetErrorString("No faces are selected. Select one or more surfaces (or mesh faces) of the object first.");
		return false;
	}

	FacePatch patch;
	if (sel && (sel->Count() > 0))
	{
		std::vector<int> faceIds;
		GFaceSelection::Iterator it(sel);
		for (int i = 0; i < sel->Size(); ++i, ++it)
		{
			GFace* gf = it;
			if (gf && (gf->Object() == po)) faceIds.push_back(gf->GetLocalID());
		}
		if (faceIds.empty())
		{
			SetErrorString("The selected faces do not belong to the active object.");
			return false;
		}
		std::vector<FacePatch> patches;
		if (!ExtractFacePatches(po, faceIds, patches))
		{
			SetErrorString("Could not get a surface triangulation for the selected faces.");
			return false;
		}
		patch = MergePatches(patches);
	}
	else
	{
		FSMeshBase* pm = fsel->GetMesh();
		if ((pm == nullptr) || ((pm != po->GetFEMesh()) && (pm != po->GetEditableMesh())))
		{
			SetErrorString("The selected mesh faces do not belong to the active object.");
			return false;
		}
		if (!ExtractMeshFacePatch(pm, fsel->ItemList(), patch))
		{
			SetErrorString("Could not get the selected mesh faces.");
			return false;
		}
	}

	if (patch.empty())
	{
		SetErrorString("The selected faces contain no triangles.");
		return false;
	}

	QApplication::setOverrideCursor(Qt::WaitCursor);
	FSMesh* mesh = PairTrianglesToQuads(patch, true);
	QApplication::restoreOverrideCursor();
	if (mesh == nullptr)
	{
		SetErrorString("Failed to convert the selected faces.");
		return false;
	}

	int nelems = mesh->Elements();
	GObject* newObj = new GMeshObject(mesh);

	static int n = 1;
	QString name = QString("%1_quads%2").arg(QString::fromStdString(po->GetName())).arg(n++);
	newObj->SetName(name.toStdString());
	newObj->CopyTransform(po);

	CCmdGroup* cmd = new CCmdGroup("Pair Triangles to Quads");
	cmd->AddCommand(new CCmdAddAndSelectObject(doc->GetGModel(), newObj));
	doc->DoCommand(cmd, name.toStdString());

	QMessageBox::information(GetMainWindow(), "Pair Triangles to Quads",
		QString("Created %1 (%2 elements)").arg(name).arg(nelems));
	return true;
}
