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

#include "GLView.h"
#include "MainWindow.h"
#include <QApplication>
#include <QQuaternion>
#include <QStyleHints>
#include "BuildPanel.h"
#include "CreatePanel.h"
#include "ModelDocument.h"
#include "PostDocument.h"
#include <GeomLib/GObject.h>
#include "GLHighlighter.h"
#include "GLCursor.h"
#include <math.h>
#include <MeshLib/MeshTools.h>
#include "GLViewTransform.h"
#include <QTimer>
#include <QCursor>
#include <QDropEvent>
#include <QGuiApplication>
#include <GLLib/GDecoration.h>
#include <GLLib/GLCamera.h>
#include <GLLib/GLContext.h>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <PostGL/GLPlaneCutPlot.h>
#include "Commands.h"
#include <chrono>
#include "DlgPickColor.h"
#include <GLWLib/GLLabel.h>
#include <GLWLib/GLCheckBox.h>
#include <GLWLib/GLTriad.h>
#include <GLWLib/GLSafeFrame.h>
#include <GLWLib/GLLegendBar.h>
#include <GLWLib/GLComposite.h>
#include "GLModelScene.h"
#include "GLViewScene.h"
#include <GLLib/glx.h>
#include <QPainterPath>
#include "Tool.h"

using namespace std::chrono;

GLViewSettings CGLView::m_view;

bool intersectsRect(const QPoint& p0, const QPoint& p1, const QRect& rt)
{
	// see if either point lies inside the rectangle
	if (rt.contains(p0)) return true;
	if (rt.contains(p1)) return true;

	// get the point coordinates
	int ax = p0.x();
	int ay = p0.y();
	int bx = p1.x();
	int by = p1.y();

	// get the rect coordinates
	int x0 = rt.x();
	int y0 = rt.y();
	int x1 = x0 + rt.width();
	int y1 = y0 + rt.height();
	if (y0 == y1) return false;
	if (x0 == x1) return false;

	// check horizontal lines
	if (ay == by)
	{
		if ((ay > y0) && (ay < y1))
		{
			if ((ax < x0) && (bx > x1)) return true;
			if ((bx < x0) && (ax > x1)) return true;
			return false;
		}
		else return false;
	}

	// check vertical lines
	if (ax == bx)
	{
		if ((ax > x0) && (ax < x1))
		{
			if ((ay < y0) && (by > y1)) return true;
			if ((by < y0) && (ay > y1)) return true;
			return false;
		}
		else return false;
	}

	// for the general case, we see if any of the four edges of the rectangle are crossed
	// top edge
	int x = ax + ((y0 - ay) * (bx - ax)) / (by - ay);
	if ((x > x0) && (x < x1))
	{
		if ((ay < y0) && (by > y0)) return true;
		if ((by < y0) && (ay > y0)) return true;
		return false;
	}

	// bottom edge
	x = ax + ((y1 - ay) * (bx - ax)) / (by - ay);
	if ((x > x0) && (x < x1))
	{
		if ((ay < y1) && (by > y1)) return true;
		if ((by < y1) && (ay > y1)) return true;
		return false;
	}

	// left edge
	int y = ay + ((x0 - ax) * (by - ay)) / (bx - ax);
	if ((y > y0) && (y < y1))
	{
		if ((ax < x0) && (bx > x0)) return true;
		if ((bx < x0) && (ax > x0)) return true;
		return false;
	}

	// right edge
	y = ay + ((x1 - ax) * (by - ay)) / (bx - ax);
	if ((y > y0) && (y < y1))
	{
		if ((ax < x1) && (bx > x1)) return true;
		if ((bx < x1) && (ax > x1)) return true;
		return false;
	}

	return false;
}

CGLPivot::CGLPivot(CGLView* view) : m_Ttor(view), m_Rtor(view), m_Stor(view)
{
	m_mode = PIVOT_SELECTION_MODE::SELECT_NONE;
	m_pos = vec3d(0, 0, 0);
}

void CGLPivot::Render(GLRenderEngine& re, int ntrans, double scale, bool bact)
{
	switch (ntrans)
	{
	case TRANSFORM_MOVE  : m_Ttor.SetScale(scale); m_Ttor.Render(re, m_mode, bact); break;
	case TRANSFORM_ROTATE: m_Rtor.SetScale(scale); m_Rtor.Render(re, m_mode, bact); break;
	case TRANSFORM_SCALE : m_Stor.SetScale(scale); m_Stor.Render(re, m_mode, bact); break;
	}
}

int CGLPivot::Pick(int ntrans, int x, int y)
{
	switch (ntrans)
	{
	case TRANSFORM_MOVE  : m_mode = m_Ttor.Pick(x, y); break;
	case TRANSFORM_ROTATE: m_mode = m_Rtor.Pick(x, y); break;
	case TRANSFORM_SCALE : m_mode = m_Stor.Pick(x, y); break;
	default:
		m_mode = PIVOT_SELECTION_MODE::SELECT_NONE;
	}
	return m_mode;
}

class GVContextMenu : public GLComposite
{
public:
	GVContextMenu(CGLView* glview) : GLComposite(50, 50, 175, 0), m_glview(glview)
	{
		const int W = w();
		const int H = 25;

		GLLabel* l = new GLLabel(0, 0, W, 30, "Physics:");
		QFont font = l->get_font();
		font.setBold(true);
		l->set_font(font);
		add_widget(l);

		GLCheckBox* w = new GLCheckBox(0, 0, W, H, "rigid bodies");
		w->m_checked = true;
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_brigid = b->m_checked;
			});
		add_widget(w);

		w = new GLCheckBox(0, 0, W, H, "rigid joints");
		w->m_checked = true;
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_bjoint = b->m_checked;
			});
		add_widget(w);

		w = new GLCheckBox(0, 0, W, H, "rigid labels");
		w->m_checked = true;
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_showRigidLabels = b->m_checked;
			});
		add_widget(w);

		w = new GLCheckBox(0, 0, W, H, "rigid walls");
		w->m_checked = true;
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_bwall = b->m_checked;
			});
		add_widget(w);

		w = new GLCheckBox(0, 0, W, H, "discrete sets");
		w->m_checked = true;
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_showDiscrete = b->m_checked;
			});
		add_widget(w);

		w = new GLCheckBox(0, 0, W, H, "material axes");
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_blma = b->m_checked;
			});
		add_widget(w);

		l = new GLLabel(0, 0, W, 30, "Display:");
		l->set_font(font);
		add_widget(l);

		m_gridLines = w = new GLCheckBox(0, 0, W, H, "grid (g)");
		w->m_checked = true;
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_bgrid = b->m_checked;
			});
		add_widget(w);

		m_meshLines = w = new GLCheckBox(0, 0, 150, 25, "mesh lines (m)");
		w->m_checked = true;
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_bmesh = b->m_checked;
			});
		add_widget(w);

		m_featureEdges = w = new GLCheckBox(0, 0, 150, 25, "feature edges (z)");
		w->m_checked = true;
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_bfeat = b->m_checked;
			});
		add_widget(w);

		m_showNormals = w = new GLCheckBox(0, 0, 150, 25, "normals (n)");
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_bnorm = b->m_checked;
			});
		add_widget(w);

		m_wireframe = w = new GLCheckBox(0, 0, 150, 25, "wireframe (w)");
		w->add_event_handler([=](GLWidget* w, int nevent) {
			GLCheckBox* b = dynamic_cast<GLCheckBox*>(w);
			GLViewSettings& vs = glview->GetViewSettings();
			vs.m_nrender = (b->m_checked ? RENDER_WIREFRAME : RENDER_SOLID);
			});
		add_widget(w);
	}

	void toggleMeshLines(bool b)
	{
		m_meshLines->m_checked = b;
	}

	void toggleGridLines(bool b)
	{
		m_gridLines->m_checked = b;
	}

	void toggleFeatureEdges(bool b)
	{
		m_featureEdges->m_checked = b;
	}

	void toggleNormals(bool b)
	{
		m_showNormals->m_checked = b;
	}

	void toggleWireframe(bool b)
	{
		m_wireframe->m_checked = b;
	}

private:
	CGLView* m_glview;
	GLCheckBox* m_meshLines;
	GLCheckBox* m_gridLines;
	GLCheckBox* m_featureEdges;
	GLCheckBox* m_showNormals;
	GLCheckBox* m_wireframe;
};

void RenderBrush(QPainter& painter, int x, int y, double R)
{
	QPen oldPen = painter.pen();
	painter.setPen(QPen(Qt::white, 2, Qt::DotLine));
	painter.setBrush(Qt::NoBrush);
	painter.drawEllipse(QPointF(x, y), R, R);
}

//-----------------------------------------------------------------------------
CGLView::CGLView(CMainWindow* pwnd, QWidget* parent) : m_pWnd(pwnd), m_pivot(this), m_select(this)
{
	m_bsnap = false;

	m_showFPS = false;

	Reset();

	m_wa = 0;
	m_wt = 0;

	m_bsel = false;

	m_nsnap = SNAP_NONE;

	m_bshift = false;
	m_bctrl = false;

	m_bpick = false;

	m_userPivot = false;

	m_coord = COORD_GLOBAL;

	// see comment in GLView.h: stands in for hover events macOS stops delivering
	m_hoverTimer = new QTimer(this);
	m_hoverTimer->setInterval(40);
	QObject::connect(m_hoverTimer, &QTimer::timeout, this, [this]() { PollHover(); });
	m_hoverTimer->start();

	// attach the highlighter to this view
	GLHighlighter::AttachToView(this);

	// attach the 3D cursor to this view
	GLCursor::AttachToView(this);

	m_recorder.AttachToView(this);

	m_ballocDefaultWidgets = true;
	m_Widget = nullptr;

	m_ptitle = nullptr;
	m_psubtitle = nullptr;
	m_ptriad = nullptr;
	m_pframe = nullptr;
	m_legend = nullptr;
	m_legendPlot = nullptr;
	m_menu = nullptr;
}

CGLView::~CGLView()
{
}

void CGLView::repaint()
{
	requestUpdate();
}
void CGLView::update()
{
	requestUpdate();
}

QRect CGLView::rect() const
{
	return QRect(0, 0, width(), height());
}

void CGLView::AllocateDefaultWidgets(bool b)
{
	m_ballocDefaultWidgets = b;
}

CGLDocument* CGLView::GetDocument()
{
	return m_pWnd->GetGLDocument();
}

void CGLView::UpdateCamera(bool hitCameraTarget)
{
	GLScene* scene = GetActiveScene();
	if (scene)
	{
		GLCamera& cam = scene->GetCamera();
		cam.Update(hitCameraTarget);
	}
}

void CGLView::changeViewMode(View_Mode vm)
{
	GLScene* scene = GetActiveScene();
	if (scene == nullptr) return;

	m_view.m_nview = vm;

	GLCamera& cam = scene->GetCamera();

	// switch to ortho view if we're not in it
	bool bortho = cam.IsOrtho();
	if (bortho == false)
	{
		m_pWnd->toggleOrtho();
	}

	SetViewMode(vm);
}

void CGLView::SetColorMap(unsigned int n)
{
	if (m_legend) m_legend->SetColorGradient(n);
}

void CGLView::mousePressEvent(QMouseEvent* ev)
{
	CGLDocument* pdoc = GetDocument();
	if (pdoc == nullptr) return;

	int ntrans = pdoc->GetTransformMode();

	int x = (int)ev->position().x();
	int y = (int)ev->position().y();

	double dpr = devicePixelRatio();
	int x_dpr = (int)(x * dpr);
	int y_dpr = (int)(y * dpr);

	// let the widget manager handle it first
	GLWidget* pw = GLWidget::get_focus();
	if (m_Widget && (m_Widget->handle(x_dpr, y_dpr, GLWEvent::GLW_PUSH) == 1))
	{
		m_pWnd->UpdateFontToolbar();
		repaint();
		return;
	}

	if (pw && (GLWidget::get_focus() == 0))
	{
		// If we get here, the current widget selection was cleared
		m_pWnd->UpdateFontToolbar();
		repaint();
	}

	// store the current point
	m_x0 = m_x1 = ev->pos().x();
	m_y0 = m_y1 = ev->pos().y();
	m_pl.clear();
	m_pl.push_back(pair<int, int>(m_x0, m_y0));

	m_bshift = (ev->modifiers() & Qt::ShiftModifier   ? true : false);
	m_bctrl  = (ev->modifiers() & Qt::ControlModifier ? true : false);

	GLViewSelector::SelectionMode mode = GLViewSelector::SELECT_REPLACE;
	if (m_bctrl) mode = GLViewSelector::SELECT_SUBTRACT;
	else if (m_bshift) mode = GLViewSelector::SELECT_ADD;
	m_select.SetSelectionMode(mode);

	Qt::MouseButton but = ev->button();

	// Re-pick the manipulator arm at the press location, so a drag works even
	// if no hover event updated it beforehand (see PollHover in GLView.h).
	if (ntrans != TRANSFORM_NONE) SelectPivot(x, y);

	int pivotMode = m_pivot.GetSelectionMode();

	if (but == Qt::LeftButton)
	{
		GLViewSettings& vs = GetViewSettings();
		if (vs.m_bselbrush && (m_bshift || m_bctrl))
		{
			m_select.BrushSelectFaces(m_x0, m_y0, (m_bctrl == false), true);
			ev->accept();
			repaint();
			return;
		}

		CDlgPickColor* pickColor = m_pWnd->GetPickColorDialog();
		if (m_pWnd->IsColorPickerActive())
		{
			GPart* pg = PickPart(x, y);
			if (pg)
			{
				CModelDocument* modelDoc = dynamic_cast<CModelDocument*>(pdoc);
				if (modelDoc)
				{
					modelDoc->AssignColor(pg, toGLColor(pickColor->GetColor()));
					repaint();
					return;
				}
			}
		}

		if ((m_bshift || m_bctrl) && (pivotMode == PIVOT_SELECTION_MODE::SELECT_NONE)) m_bsel = true;
	}
	else m_bsel = false;

	if (GLHighlighter::IsTracking())
	{
		ev->accept();
		return;
	}

	mouseIsPressed = true;

	GLScene* scene = pdoc->GetScene();

	GLCamera& cam = scene->GetCamera();
	m_oldCam = cam;
	cam.SetMoving(true);

	if (ntrans == TRANSFORM_MOVE)
	{
		m_rt = m_rg = vec3d(0, 0, 0);
	}
	else if (ntrans == TRANSFORM_ROTATE)
	{
		m_wt = 0; m_wa = 0;
	}
	else if (ntrans == TRANSFORM_SCALE)
	{
		// determine the direction of scale
		if (!m_bshift)
		{
			if (pivotMode == PIVOT_SELECTION_MODE::SELECT_X) m_ds = vec3d(1, 0, 0);
			if (pivotMode == PIVOT_SELECTION_MODE::SELECT_Y) m_ds = vec3d(0, 1, 0);
			if (pivotMode == PIVOT_SELECTION_MODE::SELECT_Z) m_ds = vec3d(0, 0, 1);
			if (pivotMode == PIVOT_SELECTION_MODE::SELECT_XY) m_ds = vec3d(1, 1, 0);
			if (pivotMode == PIVOT_SELECTION_MODE::SELECT_YZ) m_ds = vec3d(0, 1, 1);
			if (pivotMode == PIVOT_SELECTION_MODE::SELECT_XZ) m_ds = vec3d(1, 0, 1);
		}
		else m_ds = vec3d(1, 1, 1);

		FESelection* ps = pdoc->GetCurrentSelection();
		if (ps && (m_coord == COORD_LOCAL))
		{
			quatd q = ps->GetOrientation();
			q.RotateVector(m_ds);
		}

		m_ds.Normalize();
		m_st = m_sa = 1;
	}

	ev->accept();
}

void CGLView::mouseMoveEvent(QMouseEvent* ev)
{
	CGLDocument* pdoc = GetDocument();
	if (pdoc == nullptr) return;

	GLScene* scene = GetActiveScene();
	if (scene == nullptr) return;

	GObject* activeObject = GetActiveObject();

	bool bshift = (ev->modifiers() & Qt::ShiftModifier   ? true : false);
	bool bctrl  = (ev->modifiers() & Qt::ControlModifier ? true : false);
	bool balt   = (ev->modifiers() & Qt::AltModifier     ? true : false);

	int ntrans = pdoc->GetTransformMode();

	bool but1 = (ev->buttons() & Qt::LeftButton);
	bool but2 = (ev->buttons() & Qt::MiddleButton);
	bool but3 = (ev->buttons() & Qt::RightButton);

	GLViewSettings& vs = GetViewSettings();

	// get the mouse position
	int x = ev->pos().x();
	int y = ev->pos().y();

	double dpr = devicePixelRatio();
	int x_dpr = (int)(x * dpr);
	int y_dpr = (int)(y * dpr);

	// let the widget manager handle it first
	if (but1 && (m_Widget && (m_Widget->handle(x_dpr, y_dpr, GLWEvent::GLW_DRAG) == 1)))
	{
		repaint();
		m_pWnd->UpdateFontToolbar();
		return;
	}

	// if no buttons are pressed, then we update the pivot only
	if ((but1 == false) && (but2 == false) && (but3 == false))
	{
		m_hoverEventSeen = true;
		m_lastHoverPos = QPoint(x, y);
		HandleHover(x, y);
		ev->accept();
		return;
	}

	AddRegionPoint(x, y);

	GLCamera& cam = scene->GetCamera();

	View_Mode viewMode = m_view.m_nview;

	int pivotMode = m_pivot.GetSelectionMode();
	if (pivotMode == PIVOT_SELECTION_MODE::SELECT_NONE)
	{
		if (but1 && !m_bsel)
		{
			if (vs.m_bselbrush && (bshift || bctrl))
			{
				m_select.BrushSelectFaces(x, y, (bctrl == false), false);
				update();
			}
			else if (viewMode == VIEW_USER)
			{
				if (mouseIsPressed)
				{
					if (balt)
					{
						quatd qz = quatd((y - m_y1) * 0.01f, vec3d(0, 0, 1));
						cam.Orbit(qz);
					}
					else
					{
						quatd qx = quatd((y - m_y1) * 0.01f, vec3d(1, 0, 0));
						quatd qy = quatd((x - m_x1) * 0.01f, vec3d(0, 1, 0));

						cam.Orbit(qx);
						cam.Orbit(qy);
					}
					update();
				}
			}
			else SetViewMode(VIEW_USER);
		}
		else if ((but2 || (but3 && balt)) && !m_bsel)
		{
			vec3d r = vec3d(-(double)(x - m_x1), (double)(y - m_y1), 0.f);
			cam.PanView(r);
			update();
		}
		else if (but3 && !m_bsel)
		{
			if (bshift)
			{
				double D = (double) m_y1 - y;
				double s = cam.GetFinalTargetDistance()*1e-2;
				if (D < 0) s = -s;
				cam.Dolly(s);
			}
			else if (bctrl)
			{
				quatd qx = quatd((m_y1 - y)*0.001f, vec3d(1, 0, 0));
				quatd qy = quatd((m_x1 - x)*0.001f, vec3d(0, 1, 0));
				quatd q = qy*qx;

				cam.Pan(q);
			}
			else
			{
				double f = 1.0 + 0.004 * (y - m_y1);
				cam.Zoom(f);
			}

			update();

			m_pWnd->UpdateGLControlBar();
		}
		else if (but1 && m_bsel)
		{
			// this called when user is rubber-banding
			update();
		}
	}
	else if (ntrans == TRANSFORM_MOVE)
	{
		if (but1)
		{
			double f = 0.0012f*(double) cam.GetFinalTargetDistance();

			vec3d dr = vec3d(f*(x - m_x1), f*(m_y1 - y), 0);

			quatd q = cam.GetOrientation();

			q.Inverse().RotateVector(dr);
			FESelection* ps = pdoc->GetCurrentSelection();
			if (ps && ps->Size() && ps->IsMovable())
			{
				if (m_coord == COORD_LOCAL) ps->GetOrientation().Inverse().RotateVector(dr);

				if (pivotMode == PIVOT_SELECTION_MODE::SELECT_X) dr.y = dr.z = 0;
				if (pivotMode == PIVOT_SELECTION_MODE::SELECT_Y) dr.x = dr.z = 0;
				if (pivotMode == PIVOT_SELECTION_MODE::SELECT_Z) dr.x = dr.y = 0;
				if (pivotMode == PIVOT_SELECTION_MODE::SELECT_XY) dr.z = 0;
				if (pivotMode == PIVOT_SELECTION_MODE::SELECT_YZ) dr.x = 0;
				if (pivotMode == PIVOT_SELECTION_MODE::SELECT_XZ) dr.y = 0;

				if (m_coord == COORD_LOCAL) dr = ps->GetOrientation() * dr;

				m_rg += dr;
				if (bctrl)
				{
					double g = scene->GetGridScale();
					vec3d rt;
					rt.x = g * ((int)(m_rg.x / g));
					rt.y = g * ((int)(m_rg.y / g));
					rt.z = g * ((int)(m_rg.z / g));
					dr = rt - m_rt;
				}

				m_rt += dr;
				ps->Translate(dr);

				if (activeObject)
				{
					activeObject->UpdateFERenderMesh();
					CGLModelScene* scene = dynamic_cast<CGLModelScene*>(GetActiveScene());
					if (scene) scene->UpdateSelectionMesh(ps);
				}

				m_pWnd->OnSelectionTransformed();
			}
		}
	}
	else if (ntrans == TRANSFORM_ROTATE)
	{
		if (but1)
		{
			quatd q;

			double f = 0.002*((m_y1 - y) + (x - m_x1));
			if (fabs(f) < 1e-7) f = 0;

			m_wa += f;

			if (bctrl)
			{
				double da = 5 * DEG2RAD;
				int n = (int)(m_wa / da);
				f = n*da - m_wt;
			}
			if (fabs(f) < 1e-7) f = 0;

			m_wt += f;

			if (f != 0)
			{
				if (pivotMode == PIVOT_SELECTION_MODE::SELECT_X) q = quatd(f, vec3d(1, 0, 0));
				if (pivotMode == PIVOT_SELECTION_MODE::SELECT_Y) q = quatd(f, vec3d(0, 1, 0));
				if (pivotMode == PIVOT_SELECTION_MODE::SELECT_Z) q = quatd(f, vec3d(0, 0, 1));

				FESelection* ps = pdoc->GetCurrentSelection();
				if (ps && ps->Size())
				{
					if (m_coord == COORD_LOCAL)
					{
						quatd qs = ps->GetOrientation();
						q = qs * q * qs.Inverse();
					}

					q.MakeUnit();
					ps->Rotate(q, GetPivotPosition());

					if (activeObject) activeObject->UpdateFERenderMesh();
				}
			}

			m_pWnd->UpdateGLControlBar();
			repaint();
		}
	}
	else if (ntrans == TRANSFORM_SCALE)
	{
		if (but1)
		{
			double df = 1 + 0.002 * ((m_y1 - y) + (x - m_x1));

			m_sa *= df;
			if (bctrl)
			{
				double g = scene->GetGridScale();
				double st;
				st = g * ((int)((m_sa - 1) / g)) + 1;

				df = st / m_st;
			}
			m_st *= df;
			FESelection* ps = pdoc->GetCurrentSelection();
			if (ps && ps->Size())
			{
				ps->Scale(df, m_ds, GetPivotPosition());
				if (activeObject) activeObject->UpdateFERenderMesh();

				m_pWnd->UpdateGLControlBar();
				repaint();
			}	
		}
	}

	m_x1 = x;
	m_y1 = y;

	cam.Update(true);

	m_pWnd->OnCameraChanged();

	ev->accept();
}

void CGLView::mouseDoubleClickEvent(QMouseEvent* ev)
{
	if (ev->button() == Qt::LeftButton)
	{
		m_pWnd->on_actionProperties_triggered();
	}
}

void CGLView::mouseReleaseEvent(QMouseEvent* ev)
{
	bool mouseWasPressed = mouseIsPressed;
	mouseIsPressed = false;

	int x = (int)ev->position().x();
	int y = (int)ev->position().y();

	double dpr = devicePixelRatio();
	int x_dpr = (int)(x * dpr);
	int y_dpr = (int)(y * dpr);

	// let the widget manager handle it first
	if (m_Widget && (m_Widget->handle(x_dpr, y_dpr, GLWEvent::GLW_RELEASE) == 1))
	{
		ev->accept();
		m_pWnd->UpdateFontToolbar();
		repaint();
		return;
	}
	CGLDocument* pdoc = GetDocument();
	if (pdoc == nullptr) return;

	GLViewSettings& view = GetViewSettings();
	if (view.m_bselbrush)
	{
		m_select.Finish();
		ev->accept();
		return;
	}

	int ntrans = pdoc->GetTransformMode();
	int item = pdoc->GetItemMode();
	int nsel = pdoc->GetSelectionMode();
	Qt::MouseButton but = ev->button();

	if (GLHighlighter::IsTracking())
	{
		GLHighlighter::PickActiveItem();
		ev->accept();
		return;
	}

	// if the color picker is active, don't do anything
	if ((but == Qt::LeftButton) && m_pWnd->IsColorPickerActive()) return;

	// which mesh is active (surface or volume)
	int meshMode = pdoc->GetMeshMode();

	AddRegionPoint(x, y);

	GLScene* scene = pdoc->GetScene();
	GLCamera& cam = scene->GetCamera();
	cam.SetMoving(false);

	int pivotMode = m_pivot.GetSelectionMode();
	if (pivotMode == PIVOT_SELECTION_MODE::SELECT_NONE)
	{
		if (but == Qt::LeftButton)
		{
			// allow for a small "deadzone" to simplify clicking with sensitive mice.
			const int DELTA = 3; 

			// if we are in selection mode, we need to see if 
			// there is an object under the cursor
			if (((abs(m_x0-m_x1)<=DELTA) && (abs(m_y0-m_y1)<=DELTA)) || m_bsel)
			{
				if (((abs(m_x0 - m_x1) <= DELTA) && (abs(m_y0 - m_y1) <= DELTA) && (m_pl.size() < 3)))
				{
					int xc = (m_x0 + m_x1) / 2;
					int yc = (m_y0 + m_y1) / 2;
					if (item == ITEM_MESH) 
					{
						switch (nsel)
						{
						case SELECT_OBJECT  : m_select.SelectObjects (xc, yc); break;
						case SELECT_PART    : m_select.SelectParts   (xc, yc); break;
						case SELECT_SURF    : m_select.SelectSurfaces(xc, yc); break;
						case SELECT_EDGE    : m_select.SelectEdges   (xc, yc); break;
						case SELECT_NODE    : m_select.SelectNodes   (xc, yc); break;
						case SELECT_DISCRETE: m_select.SelectDiscrete(xc, yc); break;
						default:
							ev->accept();
							return ;
						};
					}
					else
					{
						if (meshMode == MESH_MODE_VOLUME)
						{
							if      (item == ITEM_ELEM) m_select.SelectFEElements(xc, yc);
							else if (item == ITEM_FACE) m_select.SelectFEFaces   (xc, yc);
							else if (item == ITEM_EDGE) m_select.SelectFEEdges   (xc, yc);
							else if (item == ITEM_NODE) m_select.SelectFENodes   (xc, yc);
						}
						else
						{
							if      (item == ITEM_FACE) m_select.SelectSurfaceFaces(xc, yc);
							else if (item == ITEM_EDGE) m_select.SelectSurfaceEdges(xc, yc);
							else if (item == ITEM_NODE) m_select.SelectSurfaceNodes(xc, yc);
						}
					}

					bool bok = false;
					vec3d r = PickPoint(xc, yc, &bok);
					if (bok)
					{
						m_bpick = true;
						Set3DCursor(r);

						emit pointPicked(r);
					}
					else m_bpick = false;

					// get the active command window
					FESelection* sel = pdoc->GetCurrentSelection();
					CBuildPanel* panel = m_pWnd->GetBuildPanel();
					if (panel)
					{
						CWindowPanel* cmdPanel = panel->GetActivePanel();
						if (cmdPanel)
						{
							if (sel && cmdPanel->OnPickEvent(*sel))
							{
								return;
							}
						}
					}

					// get the active tool (if any)
					CAbstractTool* tool = m_pWnd->GetActiveTool();
					if (sel && tool && tool->onPickEvent(*sel))
					{
						m_bsel = false;
						return;
					}
				}
				else
				{
					// allocate selection region
					int nregion = pdoc->GetSelectionStyle();
					SelectRegion* preg = 0;
					switch (nregion)
					{
					case REGION_SELECT_BOX: preg = new BoxRegion   (m_x0, m_x1, m_y0, m_y1); break;
					case REGION_SELECT_CIRCLE: preg = new CircleRegion(m_x0, m_x1, m_y0, m_y1); break;
					case REGION_SELECT_FREE: preg = new FreeRegion  (m_pl); break;
					default:
						assert(false);
					}

					if (item == ITEM_MESH)
					{
						switch (nsel)
						{
						case SELECT_OBJECT  : m_select.RegionSelectObjects (*preg); break;
						case SELECT_PART    : m_select.RegionSelectParts   (*preg); break;
						case SELECT_SURF    : m_select.RegionSelectSurfaces(*preg); break;
						case SELECT_EDGE    : m_select.RegionSelectEdges   (*preg); break;
						case SELECT_NODE    : m_select.RegionSelectNodes   (*preg); break;
						case SELECT_DISCRETE: m_select.RegionSelectDiscrete(*preg); break;
						default:
							ev->accept();
							return;
						};
					}
					else if (item == ITEM_ELEM) m_select.RegionSelectFEElems(*preg);
					else if (item == ITEM_FACE) m_select.RegionSelectFEFaces(*preg);
					else if (item == ITEM_EDGE) m_select.RegionSelectFEEdges(*preg);
					else if (item == ITEM_NODE) m_select.RegionSelectFENodes(*preg);

					delete preg;
				}

				emit selectionChanged();
				m_pWnd->Update(0, false);
			}
			else if (mouseWasPressed)
			{
				CCmdChangeView* pcmd = new CCmdChangeView(&cam, cam);
				cam = m_oldCam;
				m_Cmd.DoCommand(pcmd);
			}
		}
		else if (but == Qt::MiddleButton)
		{
			if ((m_x0 == m_x1) && (m_y0 == m_y1))
			{
				if (view.m_apply)
				{
					CBuildPanel* build = m_pWnd->GetBuildPanel();
					if (build) build->Apply();
				}
			}
			else
			{
				CCmdChangeView* pcmd = new CCmdChangeView(&cam, cam);
				cam = m_oldCam;
				m_Cmd.DoCommand(pcmd);
			}
		}
		else if (but == Qt::RightButton)
		{
			if ((m_x0 == m_x1) && (m_y0 == m_y1))
			{
				QMenu menu(m_pWnd);
				m_pWnd->BuildContextMenu(menu);
				menu.exec(ev->globalPos());
			}
			else
			{
				CCmdChangeView* pcmd = new CCmdChangeView(&cam, cam);
				cam = m_oldCam;
				m_Cmd.DoCommand(pcmd);
			}
		}
		m_bsel = false;
		repaint();
	}
	else 
	{
		FESelection* ps = pdoc->GetCurrentSelection();
		if (ps && ps->Size() && ps->IsMovable())
		{
			CCommand* cmd = nullptr;
			if ((ntrans == TRANSFORM_MOVE) && (but == Qt::LeftButton))
			{
				cmd = new CCmdTranslateSelection(pdoc, m_rt);
			}
			else if ((ntrans == TRANSFORM_ROTATE) && (but == Qt::LeftButton))
			{
				if (m_wt != 0)
				{
					quatd q;
					if (pivotMode == PIVOT_SELECTION_MODE::SELECT_X) q = quatd(m_wt, vec3d(1, 0, 0));
					if (pivotMode == PIVOT_SELECTION_MODE::SELECT_Y) q = quatd(m_wt, vec3d(0, 1, 0));
					if (pivotMode == PIVOT_SELECTION_MODE::SELECT_Z) q = quatd(m_wt, vec3d(0, 0, 1));

					if (m_coord == COORD_LOCAL)
					{
						quatd qs = ps->GetOrientation();
						q = qs * q * qs.Inverse();
					}

					q.MakeUnit();
					cmd = new CCmdRotateSelection(pdoc, q, GetPivotPosition());
					m_wt = 0;
				}
			}
			else if ((ntrans == TRANSFORM_SCALE) && (but == Qt::LeftButton))
			{
				cmd = new CCmdScaleSelection(pdoc, m_st, m_ds, GetPivotPosition());
				m_st = m_sa = 1;
			}

			if (cmd)
			{
				string s = ps->GetName();
				pdoc->AddCommand(cmd, s);
				pdoc->Update();
			}

			// TODO: Find a better way to update the GLMesh when necessary. 
			//       When I move FE nodes, I need to rebuild the GLMesh. 
			//       This still causes a delay between the GLMesh update since we do this
			//       when the mouse is released, but I'm not sure how to do this better.
	//		if (pdoc->GetActiveObject()) pdoc->GetActiveObject()->BuildGMesh();
		}
	}

	ev->accept();
}

void CGLView::wheelEvent(QWheelEvent* ev)
{
	GLScene* scene = GetActiveScene();
	if (scene == nullptr) return;

	GLCamera& cam = scene->GetCamera();

	int pivotMode = m_pivot.GetSelectionMode();

	Qt::KeyboardModifiers key = ev->modifiers();
	bool balt   = (key & Qt::AltModifier);
	Qt::MouseEventSource eventSource = ev->source();
	if (eventSource == Qt::MouseEventSource::MouseEventNotSynthesized)
	{
		int y = ev->angleDelta().y();
		if (y == 0) y = ev->angleDelta().x();
		if (balt && GetViewSettings().m_bselbrush)
		{
			float& R = GetViewSettings().m_brushSize;
			if (y < 0) R -= 2.f;
			if (y > 0) R += 2.f;
			if (R < 2.f) R = 1.f;
			if (R > 500.f) R = 500.f;
		}
		else
		{
			if (y > 0) cam.Zoom(0.95f);
			if (y < 0) cam.Zoom(1.0f / 0.95f);
		}
		repaint();
		m_pWnd->UpdateGLControlBar();
	}
	else
	{
		if (balt) {
			if (pivotMode == PIVOT_SELECTION_MODE::SELECT_NONE)
			{
				int y = ev->angleDelta().y();
				if (y > 0) cam.Zoom(0.95f);
				if (y < 0) cam.Zoom(1.0f / 0.95f);

				repaint();

				m_pWnd->UpdateGLControlBar();
			}
		}
		else {
			if (pivotMode == PIVOT_SELECTION_MODE::SELECT_NONE)
			{
				int dx = ev->pixelDelta().x();
				int dy = ev->pixelDelta().y();
				vec3d r = vec3d(-dx, dy, 0.f);
				cam.PanView(r);

				repaint();

				m_pWnd->UpdateGLControlBar();
			}
		}
	}

	cam.Update(true);
	ev->accept();
}

bool CGLView::gestureEvent(QNativeGestureEvent* ev)
{
	GLScene* scene = GetActiveScene();
	if (scene == nullptr) return true;

	GLCamera& cam = scene->GetCamera();

    if (ev->gestureType() == Qt::ZoomNativeGesture) {
        if (ev->value() < 0) {
            cam.Zoom(1./(1.0f+(float)ev->value()));
        }
        else {
            cam.Zoom(1.0f-(float)ev->value());
        }
    }
    else if (ev->gestureType() == Qt::RotateNativeGesture) {
        // rotate in-plane
        quatd qz = quatd(-2*ev->value()*0.01745329, vec3d(0, 0, 1));
        cam.Orbit(qz);
    }
    repaint();
    cam.Update(true);
    update();
    return true;
}

bool CGLView::event(QEvent* event)
{
    if (event->type() == QEvent::NativeGesture)
        return gestureEvent(static_cast<QNativeGestureEvent*>(event));
	// Drag-and-drop of files onto the graphics view.
	// NOTE: CGLView is a QWindow (embedded with createWindowContainer), so it does not
	// get the QWidget drag-and-drop handlers and must accept the drag events itself.
	if ((event->type() == QEvent::DragEnter) || (event->type() == QEvent::DragMove))
	{
		QDragMoveEvent* ev = static_cast<QDragMoveEvent*>(event);
		if (m_pWnd->CanAcceptDrop(ev->mimeData())) ev->acceptProposedAction();
		else ev->ignore();
		return true;
	}
	if (event->type() == QEvent::DragLeave)
	{
		event->accept();
		return true;
	}
	if (event->type() == QEvent::Drop)
	{
		m_pWnd->onDropEvent(static_cast<QDropEvent*>(event));
		return true;
	}
    return rhiSceneView::event(event);
}

void CGLView::keyPressEvent(QKeyEvent* ev)
{
	if (((ev->key() == Qt::Key_X) || (ev->key() == Qt::Key_Y) || (ev->key() == Qt::Key_Z)) && (ev->modifiers() & Qt::ALT))
	{
		ev->accept();

		double s = (ev->modifiers() & Qt::SHIFT ? -1 : 1);

		GLScene* scene = GetActiveScene();
		GLCamera& cam = scene->GetCamera();

		quatd dq;
		switch (ev->key())
		{
		case Qt::Key_X: dq = quatd(s * PI * 0.5, vec3d(1, 0, 0)); break;
		case Qt::Key_Y: dq = quatd(s * PI * 0.5, vec3d(0, 1, 0)); break;
		case Qt::Key_Z: dq = quatd(s * PI * 0.5, vec3d(0, 0, 1)); break;
			break;
		}

		quatd q0 = cam.GetOrientation();
		quatd q = q0 * dq * q0.Inverse();

		cam.Orbit(q);
		update();
	}
	else if ((ev->key() == Qt::Key_Return) || (ev->key() == Qt::Key_Enter))
	{
		CModelDocument* doc = dynamic_cast<CModelDocument*>(GetDocument());
		if (doc && doc->SelectHighlightedItems())
		{
			ev->accept();
			GLHighlighter::ClearHighlights();
			repaint();
		}
	}

	// pass it to the mainwindow
	m_pWnd->keyPressEvent(ev);
}

void CGLView::customInit()
{
	rhiSceneView::customInit();

	QString msg;
	msg += QString("backend = %1\n").arg(m_rhi->backendName());
	msg += QString("driver  = %1\n").arg(QString(m_rhi->driverInfo().deviceName));
	msg += QString("sample count = %1\n").arg(m_sc->sampleCount());
	m_pWnd->AddLogEntry(msg);

	GLRenderEngine* re = const_cast<GLRenderEngine*>(GetRenderEngine());
	if (re)
	{
		rhiRenderer* rhirender = dynamic_cast<rhiRenderer*>(re);
		if (rhirender)
		{
			QObject::connect(rhirender, &rhiRenderer::captureFrameReady, this, &CGLView::captureFrameReady);
		}
	}

	if (m_ballocDefaultWidgets)
	{
		m_Widget = new CGLWidgetManager();

		int Y = 0;
		m_Widget->AddWidget(m_ptitle = new GLLabel(20, 20, 300, 50, ""));
		m_ptitle->set_font_size(30);
		m_ptitle->fit_to_size();
		m_ptitle->set_label("$(filename)");
		Y += m_ptitle->h();

		m_Widget->AddWidget(m_psubtitle = new GLLabel(Y, 70, 300, 60, ""));
		m_psubtitle->set_font_size(15);
		m_psubtitle->fit_to_size();
		m_psubtitle->set_label("$(datafield) $(units)\\nTime = $(time)");

		m_Widget->AddWidget(m_ptriad = new GLTriad(0, 0, 150, 150));
		m_ptriad->align(GLW_ALIGN_LEFT | GLW_ALIGN_BOTTOM);
		
		m_Widget->AddWidget(m_pframe = new GLSafeFrame(0, 0, 800, 600));
		m_pframe->align(GLW_ALIGN_HCENTER | GLW_ALIGN_VCENTER);
		m_pframe->hide();

		m_Widget->AddWidget(m_legend = new GLLegendBar(0, 0, 120, 600));
		m_legend->align(GLW_ALIGN_RIGHT | GLW_ALIGN_VCENTER);
		m_legend->hide();

		m_Widget->AddWidget(m_legendPlot = new GLLegendBar(0, 0, 600, 120, GLLegendBar::ORIENT_HORIZONTAL));
		m_legendPlot->align(GLW_ALIGN_BOTTOM | GLW_ALIGN_HCENTER);
		m_legendPlot->hide();

		m_menu = new GVContextMenu(this);
		m_menu->align(GLW_ALIGN_RIGHT | GLW_ALIGN_TOP);
		m_Widget->AddWidget(m_menu);

		// scale widgets according to device pixel ratio
		double dpr = devicePixelRatio();
		if (dpr != 1)
		{
			for (int i = 0; i < m_Widget->Widgets(); ++i)
			{
				GLWidget* pw = m_Widget->get(i);
				pw->scale(dpr);
			}
		}
	}

	// initialize clipping planes
	Post::CGLPlaneCutPlot::InitClipPlanes();
}

void CGLView::ToggleContextMenu()
{
	GLViewSettings& vs = GetViewSettings();
	vs.showContextMenu = !vs.showContextMenu;

	if (m_menu)
	{
		if (vs.showContextMenu) m_menu->show();
		else m_menu->hide();
	}
	update();
}

void CGLView::Reset()
{
	// default display properties
	int ntheme = 0;
    if(qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark) ntheme = 1;

	m_view.Defaults(ntheme);

	if (m_view.m_defaultFGColorOption == 0)
	{
		GLWidget::set_base_color(m_view.m_defaultFGColor);
	}

	GLHighlighter::ClearHighlights();
	repaint();
}

void CGLView::UpdateWidgets()
{
	int Y = 0;
	if (m_ptitle)
	{
		m_ptitle->fit_to_size();
		Y = m_ptitle->y() + m_ptitle->h();
	}

	if (m_psubtitle)
	{
		m_psubtitle->fit_to_size();
		
		// set a min width for the subtitle otherwise the time values may get cropped
		if (m_psubtitle->w() < 150)
			m_psubtitle->resize(m_psubtitle->x(), m_psubtitle->y(), 150, m_psubtitle->h());
	}

	repaint();
}

bool CGLView::isTitleVisible() const
{
	return (m_ptitle ? m_ptitle->visible() : false);
}

void CGLView::showTitle(bool b)
{
	CGLDocument* doc = m_pWnd->GetGLDocument();
	if (doc == nullptr) return;

	doc->ShowTitle(b);
	repaint();
}

bool CGLView::isSubtitleVisible() const
{
	return (m_psubtitle ? m_psubtitle->visible() : false);
}

void CGLView::showSubtitle(bool b)
{
	CGLDocument* doc = m_pWnd->GetGLDocument();
	if (doc == nullptr) return;
	doc->ShowSubtitle(b);
	repaint();
}

void CGLView::showAxes(bool b)
{
	CGLDocument* doc = m_pWnd->GetGLDocument();
	if (doc == nullptr) return;
	doc->ShowAxes(b);
	repaint();
}

bool CGLView::showAxes() const
{
	return (m_ptriad ? m_ptriad->visible() : false);
}

QImage correct_premultiplied_image(const QImage& image)
{
	if (image.format() != QImage::Format_ARGB32_Premultiplied)
		return image;

	QImage result = QImage(image.size(), QImage::Format_ARGB32);

	for (int y = 0; y < image.height(); y++)
	{
		for (int x = 0; x < image.width(); x++)
		{
			QRgb pixel = image.pixel(x, y);
			pixel = (pixel | (0xff << 24));
			result.setPixel(x, y, pixel);
		}
	}

	return result;
}

void CGLView::CaptureScreen()
{
	GLRenderEngine* re = const_cast<GLRenderEngine*>(GetRenderEngine());
	if (re)
	{
		rhiRenderer* rhiRender = dynamic_cast<rhiRenderer*>(re);
		if (rhiRender) rhiRender->setCaptureNextFrame(true);
		frameCapturesRequested++;
		requestUpdate();
	}
}

void CGLView::captureFrameReady(QImage img)
{
	frameCapturesRequested--;
	if (frameCapturesRequested < 0) frameCapturesRequested = 0;

	if (m_rhi->isYUpInFramebuffer())
		img.mirror();

	if (m_pframe && m_pframe->visible())
	{
		// crop based on the capture frame
		// NOTE: do NOT scale by devicePixelRatio here. The GL widgets are
		// already put into device pixels at construction (see the pw->scale(dpr)
		// loop in the constructor), and snap_to_bounds() positions them against
		// the device-sized viewport, so x/y/w/h are device pixels ALREADY.
		// Scaling again puts the crop at twice the intended offset, which shows
		// up as a recording shifted right of and below the yellow rectangle.
		img = img.copy(m_pframe->x(), m_pframe->y(), m_pframe->w(), m_pframe->h());
	}

	// NOTE: The image returned from grabFrameBuffer has a format of QImage::Format_ARGB32_Premultiplied.
	// But that does not appear to be correct and as a result an image with transparency will not be
	// processed correctly. As a workaround, we modify the format by essentially stripping the alpha
	// channel. This might be a bug in Qt so should revisit when we update to a newer version. 

//	correct_premultiplied_image(img);

	if (m_recorder.IsRecording())
	{
		if (m_recorder.AddFrame(img) == false)
		{
			m_recorder.Stop();
//			QMessageBox::critical(this, "FEBio Studio", "An error occurred while writing frame to video stream.");
		}

		if (m_stopRequested && (frameCapturesRequested == 0))
		{
			m_recorder.Stop();
			m_stopRequested = false;
			UnlockSafeFrame();
			m_pWnd->UpdateTitle();
		}
	}
	else if (!m_recorder.IsPaused())
		emit captureFrameFinished(img);
}

void CGLView::updateView()
{
	repaint();
}

void CGLView::RenderDecorations(GLRenderEngine& re)
{
	if (m_deco.empty() == false)
	{
		re.setMaterial(GLMaterial::OVERLAY, GLColor::Yellow(), GLMaterial::NONE, false);
		for (int i = 0; i < m_deco.size(); ++i)
		{
			m_deco[i]->render(re);
		}
	}
}

bool CGLView::StartRecording()
{
	if (m_recorder.HasRecording())
	{
		if (m_recorder.IsRecording()) return false;

		m_recorder.Start();
		LockSafeFrame();
		return true;
	}

	return false;
}

bool CGLView::PauseRecording()
{
	if (m_recorder.HasRecording())
	{
		if (m_recorder.IsRecording())
		{
			m_recorder.Pause();
			return true;
		}
	}
	return false;
}

bool CGLView::StopRecording()
{
	if (m_recorder.HasRecording())
	{
		if (m_recorder.IsRecording() || m_recorder.IsPaused())
		{
			m_stopRequested = true;
			repaint();
			return true;
		}
	}
	return false;
}

void CGLView::onFrameFinished()
{
	rhiSceneView::onFrameFinished();

	if (!m_recorder.IsRecording() || m_stopRequested)
	{
		if (frameCapturesRequested > 0)
		{
			// When the user requests a screen grab, on some backends it won't be
			// available. So, we keep rerendering the scene until the screen grab is processed. 
			requestUpdate();
		}
	}
}

void CGLView::RenderScene(GLRenderEngine& re)
{
	GLScene* scene = GetActiveScene();
	if (scene == nullptr) return;

	GLViewSettings& view = GetViewSettings();
	GLColor c1, c2;
	GLRenderEngine::GradientType orient = GLRenderEngine::HORIZONTAL;
	switch (view.m_nbgstyle)
	{
	case 0: c1 = c2 = view.m_col1; break;
	case 1: c1 = c2 = view.m_col2; break;
	case 2: c1 = view.m_col1; c2 = view.m_col2; orient = GLRenderEngine::HORIZONTAL; break;
	case 3: c1 = view.m_col1; c2 = view.m_col2; orient = GLRenderEngine::VERTICAL; break;
	}
	re.setBackgroundGradient(c1, c2, orient);

	// position the light
	vec3f lp = m_view.m_light; lp.Normalize();
	re.setLightPosition(0, lp);
	float a = m_view.m_ambient;
	float d = m_view.m_diffuse;
	re.setLightAmbientColor(0, GLColor::FromRGBf(a, a, a));
	re.setLightDiffuseColor(0, GLColor::FromRGBf(d, d, d));
	if (view.m_bLighting)
	{
		re.setLightEnabled(0, true);
	}
	else
	{
		re.setLightEnabled(0, false);
	}

	GLCamera& cam = scene->GetCamera();
	cam.MakeActive();
	cam.SetOrthoProjection(cam.IsOrtho());

	GLContext& rc = m_rc;
	rc.m_cam = &cam;
	rc.m_settings = &view;

	// TODO: move to scene's render function?
	scene->PositionCameraInScene(re);

	time_point<steady_clock> startTime = steady_clock::now();
	scene->Render(re, rc);
	time_point<steady_clock> stopTime = steady_clock::now();
	double sec = duration_cast<duration<double>>(stopTime - startTime).count();
	double fps = (sec != 0 ? 1.0 / sec : 0);

	if (m_fps.size() >= 10) m_fps.pop_back();
	m_fps.push_front(fps);
	
	RenderPivot(re);

	RenderDecorations(re);

	if (m_recorder.IsRecording())
	{
		if (!m_stopRequested)
		{
			rhiRenderer* rhiRender = dynamic_cast<rhiRenderer*>(&re);
			if (rhiRender)
			{
				frameCapturesRequested++;
				rhiRender->setCaptureNextFrame(true);
			}
		}
		else if (frameCapturesRequested <= 0)
		{
			m_recorder.Stop();
			m_stopRequested = false;
			UnlockSafeFrame();
			m_pWnd->UpdateTitle();	
		}
	}

	rhiRenderer* rhiRender = dynamic_cast<rhiRenderer*>(&re);
	if (rhiRender == nullptr) return;
	rhiRender->useOverlayImage(renderOverlay);
}

void CGLView::RenderOverlay(GLRenderEngine& re, QPainter& painter)
{
	// compose the overlay image
	RenderOverlayComponents(painter);

	// the triad requires a bit of special handling
	rhiRenderer* rhiRender = dynamic_cast<rhiRenderer*>(&re);
	if (rhiRender && m_ptriad)
	{
		GLScene* scene = GetActiveScene();
		if (scene == nullptr) return;

		GLCamera& cam = scene->GetCamera();

		QRhiViewport vp = { (float)m_ptriad->x(), (float)m_ptriad->y(), (float)m_ptriad->w(), (float)m_ptriad->h() };
		quatd q = cam.GetOrientation();
		QMatrix4x4 Q; Q.rotate(QQuaternion(q.w, q.x, q.y, q.z));
		m_ptriad->setOrientation(q);
		rhiRender->setTriadInfo(Q, vp);

		rhiRender->showTriad(m_ptriad->visible());
	}
}

void CGLView::RenderOverlayComponents(QPainter& painter)
{
	GLViewSettings& vs = GetViewSettings();

	DrawWidgets(painter);
	RenderTags(painter);

	double dpr = devicePixelRatio();
	int x_dpr = (int)(m_x1 * dpr);
	int y_dpr = (int)(m_y1 * dpr);

	if (vs.m_bselbrush) RenderBrush(painter, x_dpr, y_dpr, vs.m_brushSize*dpr);

	if (m_bsel && (m_pivot.GetSelectionMode() == PIVOT_SELECTION_MODE::SELECT_NONE)) RenderRubberBand(painter);

	if (m_recorder.IsPaused())
	{
		QTextOption to;
		QFont font = painter.font();
		font.setPointSize(24);
		painter.setFont(font);
		painter.setPen(QPen(Qt::red));
		to.setAlignment(Qt::AlignRight | Qt::AlignTop);
		painter.drawText(rect(), "Recording paused", to);
	}

	// show render stats
	ShowFPS(m_showFPS);
	if (m_showFPS)
	{
		double fps = 0;
		if (!m_fps.empty())
		{
			for (double f : m_fps) fps += f;
			fps /= (m_fps.size());
		}

		const int fieldWidth = 8;

		double dpr = devicePixelRatio();

		QRect rt = rect();
		rt.setWidth(rt.width() * dpr);
		rt.setHeight(rt.height() * dpr);
		QTextOption to;
		QFont font = painter.font();
		const int fontSize = (int)(16*dpr);
		font.setFamily("consolas");
		font.setPointSize(fontSize);
		painter.setFont(font);
		painter.setPen(QPen(Qt::red));
		to.setAlignment(Qt::AlignRight | Qt::AlignTop);
		painter.drawText(rt, QString("FPS:%1").arg(fps, fieldWidth, 'f', 2), to);

		int Yinc = fontSize + (int)(5*dpr);

		const GLRenderEngine* re = GetRenderEngine();
		if (re)
		{
			QString t;
			GLRenderStats stats = re->GetRenderStats();
			const double MB = 1024.0 * 1024.0;
			const double KB = 1024.0;

			// triangles
			int Y = rt.y() + Yinc;
			rt.setY(Y);
			float tris = (float)stats.triangles;
			if (tris < KB)
			{
				t = QString("%1").arg(stats.triangles);
			}
			else
			{
				QChar suffix(' ');
				if (tris > MB) { tris /= MB; suffix = 'M'; }
				else if (tris > KB) { tris /= KB; suffix = 'K'; }
				t = QString("%1%2").arg(tris, 0, 'g', 3).arg(suffix);
			}
			painter.drawText(rt, QString("Tris:%1").arg(t, fieldWidth), to);

			// lines
			Y += Yinc;
			rt.setY(Y);
			float lines = (float)stats.lines;
			if (lines < KB)
			{
				t = QString("%1").arg(stats.lines);
			}
			else
			{
				QChar suffix(' ');
				if (lines > MB) { lines /= MB; suffix = 'M'; }
				else if (lines > KB) { lines /= KB; suffix = 'K'; }
				t = QString("%1%2").arg(lines, 0, 'g', 3).arg(suffix);
			}
			painter.drawText(rt, QString("Lines:%1").arg(t, fieldWidth), to);

			// points
			Y += Yinc;
			rt.setY(Y);
			float points = (float)stats.points;
			if (points < KB)
			{
				t = QString("%1").arg(stats.points);
			}
			else
			{
				QChar suffix(' ');
				if (points > MB) { points /= MB; suffix = 'M'; }
				else if (points > KB) { points /= KB; suffix = 'K'; }
				t = QString("%1%2").arg(points, 0, 'g', 3).arg(suffix);
			}
			painter.drawText(rt, QString("Points:%1").arg(t, fieldWidth), to);

			// caches
			Y += Yinc;
			rt.setY(Y);
			t = QString("%1").arg(stats.cachedObjects);
			painter.drawText(rt, QString("Caches:%1").arg(t, fieldWidth), to);

			// upload
			Y += Yinc;
			rt.setY(Y);
			double uploadMB = (double) stats.dataUploadSize / MB;
			t = QString("%1MB").arg(uploadMB, 0, 'f', 3);
			painter.drawText(rt, QString("upload:%1").arg(t, fieldWidth), to);

			// scene stats
			GLScene* scene = GetActiveScene();
			if (scene)
			{
				painter.setPen(QPen(QColor(255, 128, 0)));
				GLSceneStats stats = scene->GetStats();

				Y += Yinc;
				rt.setY(Y);
				t = QString("%1").arg(stats.updates);
				painter.drawText(rt, QString("updates:%1").arg(t, fieldWidth), to);

				Y += Yinc;
				rt.setY(Y);
				t = QString("%1").arg(stats.rebuilds);
				painter.drawText(rt, QString("rebuilds:%1").arg(t, fieldWidth), to);
			}
		}
	}
}

void CGLView::DrawWidgets(QPainter& painter)
{
	if (m_Widget == nullptr) return;
	CGLDocument* doc = m_pWnd->GetGLDocument();
	if (doc == nullptr) return;

	// Update GLWidget string table for post rendering
	CGLModelDocument* glDoc = dynamic_cast<CGLModelDocument*>(m_pWnd->GetDocument());
	if (glDoc)
	{
		GLWidget::addToStringTable("$(filename)", glDoc->GetDocFileName());
		GLWidget::addToStringTable("$(datafield)", glDoc->GetFieldString());
		GLWidget::addToStringTable("$(units)", glDoc->GetFieldUnits());
		GLWidget::addToStringTable("$(time)", glDoc->GetCurrentTimeValue());
	}

	GLViewScene* scene = dynamic_cast<GLViewScene*>(GetActiveScene());

	// update the triad
	if (m_ptriad)
	{
		if (doc->ShowAxes()) m_ptriad->show(); else m_ptriad->hide();
		m_ptriad->setOrientation(scene->GetCamera().GetOrientation());
	}

	if (m_ptitle)
	{
		if (doc->ShowTitle()) m_ptitle->show(); else m_ptitle->hide();
	}
	if (m_psubtitle)
	{
		if (doc->ShowSubtitle()) m_psubtitle->show(); else m_psubtitle->hide();
	}
	if (m_legend)
	{
		bool bshow = false;
		if (scene)
		{
			LegendData l = scene->GetLegendData(0);
			if (l.isValid())
			{
				m_legend->SetColorGradient(l.colormap);
				m_legend->SetRange(l.vmin, l.vmax);
				m_legend->SetDivisions(l.ndivs);
				m_legend->SetSmoothTexture(l.smooth);
				bshow = true;
			}
		}

		if (bshow) m_legend->show();
		else m_legend->hide();
	}
	if (m_legendPlot)
	{
		bool bshow = false;
		if (scene)
		{
			LegendData data = scene->GetLegendData(1);
			if (data.isValid())
			{
				m_legendPlot->SetColorGradient(data.colormap);
				m_legendPlot->SetRange((float)data.vmin, (float)data.vmax);
				m_legendPlot->SetDivisions(data.ndivs);
				m_legendPlot->SetSmoothTexture(data.smooth);
				m_legendPlot->SetType(data.discrete ? GLLegendBar::DISCRETE : GLLegendBar::GRADIENT);

				if (data.title.empty()) {
					m_legendPlot->set_label(nullptr); m_legendPlot->ShowTitle(false);
				}
				else {
					m_legendPlot->copy_label(data.title.c_str());
					m_legendPlot->ShowTitle(true);
				}

				bshow = true;
			}
		}
		if (bshow) m_legendPlot->show();
		else m_legendPlot->hide();
	}

	// only show menu on model docs
	if (m_menu)
	{
		bool showMenu = GetViewSettings().showContextMenu;
		if (dynamic_cast<CModelDocument*>(doc) == nullptr)
			showMenu = false;

		if (showMenu && !m_menu->visible()) m_menu->show();
		if (!showMenu && m_menu->visible()) m_menu->hide();
	}

	GLPainter glpainter(&painter, nullptr);
	m_Widget->DrawWidgets(&glpainter);
}

void CGLView::ShowMeshData(bool b)
{
	GetViewSettings().m_bcontour = b;
	GLScene* scene = GetActiveScene();
	if (scene) scene->Update();
}

void CGLView::SetCoordinateSystem(int nmode)
{
	m_coord = nmode;
}

void CGLView::UndoViewChange()
{
	if (m_Cmd.CanUndo()) m_Cmd.UndoCommand();
	repaint();
}

void CGLView::RedoViewChange()
{
	if (m_Cmd.CanRedo()) m_Cmd.RedoCommand();
	repaint();
}

void CGLView::ClearCommandStack()
{
	m_Cmd.Clear();
}

//-----------------------------------------------------------------------------
// This function renders the manipulator at the current pivot
//
void CGLView::RenderPivot(GLRenderEngine& re)
{
	CGLDocument* pdoc = dynamic_cast<CGLDocument*>(GetDocument());
	if (pdoc == nullptr) return;

	int ntrans = pdoc->GetTransformMode();
	if (ntrans == TRANSFORM_NONE) return;

	// get the current selection
	FESelection* ps = pdoc->GetCurrentSelection();

	// make there is something selected
	if (!ps || (ps->Size() == 0)) return;

	// get the global position of the pivot
	// this is where we place the manipulator
	vec3d rp = GetPivotPosition();

	GLScene* scene = GetActiveScene();
	GLCamera& cam = scene->GetCamera();

	// determine the scale of the manipulator
	// we make it depend on the target distanceso that the 
	// manipulator will look about the same size regardless the zoom
	double d = 0.1*cam.GetTargetDistance();

	// push the modelview matrix
	re.pushTransform();

	// position the manipulator
	re.translate(rp);

	// orient the manipulator
	// (we always use local for post docs)
	int orient = m_coord;
	if (orient == COORD_LOCAL)
	{
		quatd q = ps->GetOrientation();
		re.rotate(q);
	}

	// render the manipulator
	int nitem = pdoc->GetItemMode();
	int nsel = pdoc->GetSelectionMode();
	bool bact = ps->IsMovable();
	m_pivot.Render(re, ntrans, d, bact);

	// restore the modelview matrix
	re.popTransform();
}

void CGLView::RenderRubberBand(QPainter& painter)
{
	// Get the document
	CGLDocument* pdoc = GetDocument();
	if (pdoc == nullptr) return;

	int nstyle = pdoc->GetSelectionStyle();

	painter.setPen(QPen(Qt::white, 2, Qt::DotLine));
	painter.setBrush(Qt::NoBrush);

	double dpr = devicePixelRatio();

	int x0 = (int)(dpr * m_x0);
	int x1 = (int)(dpr * m_x1);
	int y0 = (int)(dpr * m_y0);
	int y1 = (int)(dpr * m_y1);

	switch (nstyle)
	{
	case REGION_SELECT_BOX: 
		painter.drawRect(x0, y0, x1-x0, y1-y0); 
		break;
	case REGION_SELECT_CIRCLE:
		{
			double dx = (x1 - x0);
			double dy = (y1 - y0);
			double R = sqrt(dx*dx + dy*dy);
			painter.drawEllipse(QPointF(x0, y0), R, R);
		}
		break;
	case REGION_SELECT_FREE:
		{
			QPainterPath path;
			x0 = (int)(dpr * m_pl[0].first);
			y0 = (int)(dpr * m_pl[0].second);
			path.moveTo(QPoint(x0, y0));
			for (int i = 1; i < m_pl.size(); ++i)
			{
				x1 = (int)(dpr * m_pl[i].first);
				y1 = (int)(dpr * m_pl[i].second);
				path.lineTo(x1, y1);
			}
			painter.drawPath(path);
		}
		break;
	}
}

void CGLView::ShowSafeFrame(bool b)
{
	if (m_pframe)
	{
		if (b) m_pframe->show();
		else m_pframe->hide();
	}
}

bool CGLView::ShowSafeFrame() const
{
	if (m_pframe) return m_pframe->visible();
	return false;
}

QRect CGLView::CaptureFrameRect() const
{
	QSize sz = size();
	QRect rc(0, 0, sz.width(), sz.height());
	if (m_pframe && m_pframe->visible())
	{
		rc.setX(m_pframe->x());
		rc.setY(m_pframe->y());
		rc.setWidth(m_pframe->w());
		rc.setHeight(m_pframe->h());
	}
	return rc;
}

void CGLView::SetViewMode(View_Mode n)
{
	GLScene* scene = GetActiveScene();
	if (scene == nullptr) return;

	GLGrid& grid = scene->GetGrid();

	GLViewSettings& view = GetViewSettings();
	int c = view.m_nconv;
	quatd q;

	switch (c) {
        case CONV_FR_XZ:
        {
            // set the plane orientation
            switch (n)
            {
                case VIEW_FRONT:
                case VIEW_BACK: q = quatd(90 * DEG2RAD, vec3d(1, 0, 0)); break;
                case VIEW_RIGHT:
                case VIEW_LEFT: q = quatd(90 * DEG2RAD, vec3d(1, 0, 0)); q *= quatd(90 * DEG2RAD, vec3d(0, 1, 0)); break;
                case VIEW_TOP:
                case VIEW_BOTTOM:
                case VIEW_ISOMETRIC:
                case VIEW_USER: q = quatd(0, vec3d(0, 0, 1)); break;
                default:
                    assert(false);
            }
            
            view.m_nview = n;
            grid.SetOrientation(q);
            
            // set the camera orientation
            switch (n)
            {
                case VIEW_TOP: q = quatd(0, vec3d(0, 0, 1)); break;
                case VIEW_BOTTOM: q = quatd(180 * DEG2RAD, vec3d(1, 0, 0)); break;
                case VIEW_LEFT: q = quatd(-90 * DEG2RAD, vec3d(1, 0, 0)); q *= quatd(-90 * DEG2RAD, vec3d(0, 0, 1)); break;
                case VIEW_RIGHT: q = quatd(-90 * DEG2RAD, vec3d(1, 0, 0)); q *= quatd(90 * DEG2RAD, vec3d(0, 0, 1)); break;
                case VIEW_FRONT: q = quatd(-90 * DEG2RAD, vec3d(1, 0, 0)); break;
                case VIEW_BACK: q = quatd(-90 * DEG2RAD, vec3d(1, 0, 0)); q *= quatd(180 * DEG2RAD, vec3d(0, 0, 1)); break;
                case VIEW_ISOMETRIC: q = quatd(56.6003 * DEG2RAD, vec3d(0.590284, -0.769274, -0.244504))*quatd(-90 * DEG2RAD, vec3d(1, 0, 0)); break;
                case VIEW_USER: repaint(); return;
            }
        }
            break;
        case CONV_FR_XY:
        {
            // set the plane orientation
            switch (n)
            {
                case VIEW_FRONT:
                case VIEW_BACK: q = quatd(0, vec3d(0,1,0)); break;
                case VIEW_RIGHT:
                case VIEW_LEFT: q = quatd( 90*DEG2RAD, vec3d(0,1,0)); break;
                case VIEW_TOP:
                case VIEW_BOTTOM: q = quatd(-90*DEG2RAD, vec3d(1,0,0)); break;
                case VIEW_ISOMETRIC:
                case VIEW_USER: q = quatd(0, vec3d(0, 0, 1)); break;
                default:
                    assert(false);
            }
            
			view.m_nview = n;
			grid.SetOrientation(q);

            // set the camera orientation
            switch (n)
            {
                case VIEW_FRONT : q = quatd(0, vec3d(1,0,0)); break;
                case VIEW_BACK  : q = quatd(180*DEG2RAD, vec3d(0,1,0)); break;
                case VIEW_LEFT  : q = quatd(-90*DEG2RAD, vec3d(0,1,0)); break;
                case VIEW_RIGHT : q = quatd( 90*DEG2RAD, vec3d(0,1,0)); break;
                case VIEW_TOP   : q = quatd(-90*DEG2RAD, vec3d(1,0,0)); break;
                case VIEW_BOTTOM: q = quatd( 90*DEG2RAD, vec3d(1,0,0)); break;
                case VIEW_ISOMETRIC: q = quatd(56.6003 * DEG2RAD, vec3d(0.590284, -0.769274, -0.244504)); break;
                case VIEW_USER: repaint(); return;
            }
        }
            break;
        case CONV_US_XY:
        {
            // set the plane orientation
            switch (n)
            {
                case VIEW_FRONT:
                case VIEW_BACK: q = quatd(0, vec3d(1,0,0)); break;
                case VIEW_RIGHT:
                case VIEW_LEFT: q = quatd(-90*DEG2RAD, vec3d(0,1,0)); break;
                case VIEW_TOP:
                case VIEW_BOTTOM: q = quatd( 90*DEG2RAD, vec3d(1,0,0)); break;
                case VIEW_ISOMETRIC:
                case VIEW_USER: q = quatd(0, vec3d(0, 0, 1)); break;
                default:
                    assert(false);
            }
            
			view.m_nview = n;
			grid.SetOrientation(q);

            // set the camera orientation
            switch (n)
            {
                case VIEW_FRONT : q = quatd(0, vec3d(1,0,0)); break;
                case VIEW_BACK  : q = quatd(180*DEG2RAD, vec3d(0,1,0)); break;
                case VIEW_LEFT  : q = quatd( 90*DEG2RAD, vec3d(0,1,0)); break;
                case VIEW_RIGHT : q = quatd(-90*DEG2RAD, vec3d(0,1,0)); break;
                case VIEW_TOP   : q = quatd( 90*DEG2RAD, vec3d(1,0,0)); break;
                case VIEW_BOTTOM: q = quatd(-90*DEG2RAD, vec3d(1,0,0)); break;
                case VIEW_ISOMETRIC: q = quatd(56.6003 * DEG2RAD, vec3d(0.590284, -0.769274, -0.244504)); break;
                case VIEW_USER: repaint(); return;
            }
        }
		break;
	}

	scene->GetCamera().SetOrientation(q);

	// determine the colors for the major axis
	GLColor cx, cy;
	switch (n)
	{
	case VIEW_USER:
	case VIEW_ISOMETRIC:
	case VIEW_TOP:
	case VIEW_BOTTOM: cx = GLColor(200, 0, 0); cy = GLColor(0, 200, 0); break;
	case VIEW_RIGHT:
	case VIEW_LEFT:  cx = GLColor(0, 200, 0); cy = GLColor(0, 0, 255); break;
	case VIEW_FRONT:
	case VIEW_BACK:  cx = GLColor(200, 0, 0); cy = GLColor(0, 0, 255); break;
	}
	scene->GetGrid().SetAxesColors(cx, cy);

	// set the camera target
	//	m_Cam.SetTarget(vec3d(0,0,0));

	repaint();
}

void CGLView::TogglePerspective(bool b)
{
	GLScene* scene = GetActiveScene();
	if (scene == nullptr) return;

	GLCamera& cam = scene->GetCamera();
	cam.SetOrthoProjection(b);
	repaint();
}

void CGLView::AddRegionPoint(int x, int y)
{
	if (m_pl.empty()) m_pl.push_back(pair<int, int>(x, y));
	else
	{
		pair<int, int>& p = m_pl[m_pl.size() - 1];
		if ((p.first != x) || (p.second != y)) m_pl.push_back(pair<int, int>(x, y));
	}
}

void CGLView::AddDecoration(GDecoration* deco)
{
	if (deco == nullptr) return;
	// make sure the deco is not defined
	for (int i = 0; i < m_deco.size(); ++i)
	{
		if (deco == m_deco[i]) return;
	}
	m_deco.push_back(deco);
}

void CGLView::RemoveDecoration(GDecoration* deco)
{
	if (deco == nullptr) return;
	for (int i = 0; i < m_deco.size(); ++i)
	{
		if (deco == m_deco[i])
		{
			m_deco.erase(m_deco.begin() + i);
			return;
		}
	}
}

// Handle a button-less mouse move at (x, y) (logical pixels): update the
// pivot manipulator highlight, or the item highlighter.
void CGLView::HandleHover(int x, int y)
{
	CGLDocument* pdoc = GetDocument();
	if ((pdoc == nullptr) || (GetActiveScene() == nullptr)) return;

	GLViewSettings& vs = GetViewSettings();

	int ntrans = pdoc->GetTransformMode();
	if (ntrans != TRANSFORM_NONE)
	{
		if (SelectPivot(x, y)) repaint();
	}
	else
	{
		if (GLHighlighter::IsTracking() || vs.m_showHighlights)
		{
			switch (pdoc->GetSelectionMode())
			{
			case SELECT_EDGE: HighlightEdge(x, y); break;
			case SELECT_NODE: HighlightNode(x, y); break;
			case SELECT_SURF: HighlightSurface(x, y); break;
			case SELECT_PART: HighlightPart(x, y); break;
			}
		}
	}

	// we need to repaint if brush selection is on so the brush can be redrawn
	if (vs.m_bselbrush)
	{
		m_x1 = x;
		m_y1 = y;
		repaint();
	}
}

// On macOS, after a modal dialog the embedded RHI window can stop receiving
// button-less mouse-move events. Poll the cursor and run the hover logic
// whenever it moved inside the view without a real event arriving.
void CGLView::PollHover()
{
	if (!isExposed()) return;
	if (QGuiApplication::mouseButtons() != Qt::NoButton) return;

	QPoint p = mapFromGlobal(QCursor::pos());
	if ((p.x() < 0) || (p.y() < 0) || (p.x() >= width()) || (p.y() >= height())) return;
	if (p == m_lastHoverPos) return;

	m_lastHoverPos = p;

	// real hover events are arriving; nothing to do
	if (m_hoverEventSeen) { m_hoverEventSeen = false; return; }

	HandleHover(p.x(), p.y());
}

// Select an arm of the pivot manipulator
bool CGLView::SelectPivot(int x, int y)
{
	// store the old pivot mode
	int oldMode = m_pivot.GetSelectionMode();

	// get the transformation mode
	int ntrans = GetDocument()->GetTransformMode();

	// get a new pivot mode
	int newMode = m_pivot.Pick(ntrans, x, y);

	return (newMode != oldMode);
}

//-----------------------------------------------------------------------------
// highlight edges
void CGLView::HighlightEdge(int x, int y)
{
	CModelDocument* pdoc = dynamic_cast<CModelDocument*>(GetDocument());
	if (pdoc == nullptr) return;

	GLViewSettings& view = GetViewSettings();

	// get the fe model
	FSModel* ps = pdoc->GetFSModel();
	GModel& model = ps->GetModel();

	// set up selection buffer
	int nsize = 5 * model.Edges();
	if (nsize == 0) return;

	GLViewTransform transform(this);

	int X = x;
	int Y = y;
	int S = 4;
	QRect rt(X - S, Y - S, 2 * S, 2 * S);

	CGLModelScene* scene = dynamic_cast<CGLModelScene*>(GetActiveScene());
	if (scene == nullptr) return;

	GEdge* closestEdge = 0;
	double zmin = 0.0;
	std::vector<GLObjectItem*> objItems = scene->GetGLObjectItems();
	for (auto item : objItems)
	{
		GObject* po = item->GetGObject();
		if (po->IsVisible())
		{
			Transform T = item->GetTransform();
			GLMesh* mesh = po->GetRenderMesh(); assert(mesh);
			if (mesh)
			{
				int edges = mesh->Edges();
				for (int j = 0; j<edges; ++j)
				{
					GLMesh::EDGE& edge = mesh->Edge(j);

					if ((edge.n[0] != -1) && (edge.n[1] != -1))
					{
						vec3d r0 = T.LocalToGlobal(to_vec3d(mesh->Node(edge.n[0]).r));
						vec3d r1 = T.LocalToGlobal(to_vec3d(mesh->Node(edge.n[1]).r));

						vec3d p0 = transform.WorldToScreen(r0);
						vec3d p1 = transform.WorldToScreen(r1);

						if (intersectsRect(QPoint((int)p0.x, (int)p0.y), QPoint((int)p1.x, (int)p1.y), rt))
						{
							if ((closestEdge == 0) || (p0.z < zmin))
							{
								closestEdge = po->Edge(edge.pid);
								zmin = p0.z;
							}
						}
					}
				}
			}
		}
	}
	if (closestEdge != 0) GLHighlighter::SetActiveItem(closestEdge);
	else GLHighlighter::SetActiveItem(0);
}

//-----------------------------------------------------------------------------
// highlight nodes
void CGLView::HighlightNode(int x, int y)
{
	CModelDocument* pdoc = dynamic_cast<CModelDocument*>(GetDocument());
	if (pdoc == nullptr) return;

	GLViewSettings& view = GetViewSettings();

	// get the fe model
	FSModel* ps = pdoc->GetFSModel();
	GModel& model = ps->GetModel();

	// set up selection buffer
	int nsize = 5 * model.Nodes();
	if (nsize == 0) return;

	GLViewTransform transform(this);

	int X = x;
	int Y = y;
	int S = 4;
	QRect rt(X - S, Y - S, 2 * S, 2 * S);

	int Objects = model.Objects();
	GNode* closestNode = nullptr;
	double zmin = 0.0;
	for (int i = 0; i < Objects; ++i)
	{
		GObject* po = model.Object(i);
		if (po->IsVisible())
		{
			int nodes = po->Nodes();
			for (int j = 0; j < nodes; ++j)
			{
				GNode* pn = po->Node(j);

				vec3d r = pn->Position();

				vec3d p = transform.WorldToScreen(r);

				if (rt.contains(QPoint((int)p.x, (int)p.y)))
				{
					if ((closestNode == nullptr) || (p.z < zmin))
					{
						closestNode = pn;
						zmin = p.z;
					}
				}
			}
		}
	}
	if (closestNode != nullptr) GLHighlighter::SetActiveItem(closestNode);
	else GLHighlighter::SetActiveItem(nullptr);
}

void CGLView::HighlightSurface(int x, int y)
{
	CModelDocument* pdoc = dynamic_cast<CModelDocument*>(GetDocument());
	if (pdoc == nullptr) return;

	GLViewSettings& view = GetViewSettings();

	// get the fe model
	FSModel* ps = pdoc->GetFSModel();
	GModel& model = ps->GetModel();

	// set up selection buffer
	int nsize = 5 * model.Edges();
	if (nsize == 0) return;

	GLViewTransform transform(this);

	int X = x;
	int Y = y;
	int S = 4;
	QRect rt(X - S, Y - S, 2 * S, 2 * S);

	// convert the point to a ray
	Ray ray = transform.PointToRay(x, y);

//	double* a = PlaneCoordinates();
	GFace* closestSurface = nullptr;
	double minDist = 0;
	Intersection q;

	CGLModelScene* scene = dynamic_cast<CGLModelScene*>(GetActiveScene());
	if (scene == nullptr) return;

	std::vector<GLObjectItem*> objItems = scene->GetGLObjectItems();
	for (auto item : objItems)
	{
		GObject* po = item->GetGObject();
		if (po->IsVisible())
		{
			Ray localRay;
			Transform T = item->GetTransform();
			localRay.origin = T.GlobalToLocal(ray.origin);
			localRay.direction = T.GlobalToLocalNormal(ray.direction);
			GLMesh* mesh = po->GetRenderMesh(); assert(mesh);
			if (mesh)
			{
				int surfs = po->Faces();
				for (int k = 0; k < surfs; ++k)
				{
					GFace* gface = po->Face(k);
					if (gface->IsVisible() && !gface->IsSelected())
					{
						const GLMesh::SURFACE_PARTITION& pk = mesh->SurfacePartition(k);
						int NF = pk.nf;
						int N0 = pk.n0;
						for (int j = 0; j < NF; ++j)
						{
							GLMesh::FACE& face = mesh->Face(j + N0);

							vec3d r0 = to_vec3d(face.vr[0]);
							vec3d r1 = to_vec3d(face.vr[1]);
							vec3d r2 = to_vec3d(face.vr[2]);

							Triangle tri = { r0, r1, r2, to_vec3d(face.fn)};
							if (IntersectTriangle(localRay, tri, q, false))
							{
								vec3d q1 = T.LocalToGlobal(q.point);
//								if ((ShowPlaneCut() == false) || (q1.x * a[0] + q1.y * a[1] + q1.z * a[2] + a[3] > 0))
								{
									double distance = ray.direction * (q1 - ray.origin);
									if ((closestSurface == 0) || ((distance >= 0.0) && (distance < minDist)))
									{
										if ((gface->IsSelected() == false) || (m_bctrl))
										{
											closestSurface = po->Face(face.pid);
											minDist = distance;
										}
									}
								}
							}
						}
					}
				}
			}
		}
	}
	if (closestSurface != nullptr) GLHighlighter::SetActiveItem(closestSurface);
	else GLHighlighter::SetActiveItem(nullptr);
}

GPart* CGLView::PickPart(int x, int y)
{
	CModelDocument* pdoc = dynamic_cast<CModelDocument*>(GetDocument());
	if (pdoc == nullptr) return nullptr;

	// Get the model
	FSModel* ps = pdoc->GetFSModel();
	GModel& model = ps->GetModel();

	if (model.Parts() == 0) return nullptr;

	// convert the point to a ray
	GLViewTransform transform(this);
	Ray ray = transform.PointToRay(x, y);

	GPart* closestPart = nullptr;
	Intersection q;
	double minDist = 0;
//	double* a = PlaneCoordinates();

	CGLModelScene* scene = dynamic_cast<CGLModelScene*>(GetActiveScene());
	if (scene == nullptr) return nullptr;

	std::vector<GLObjectItem*> objItems = scene->GetGLObjectItems();
	for (auto item : objItems)
	{
		GObject* po = item->GetGObject();
		if (po->IsVisible())
		{
			Transform T = item->GetTransform();
			GLMesh* mesh = po->GetRenderMesh();
			if (mesh)
			{
				int NF = mesh->Faces();
				for (int j = 0; j < NF; ++j)
				{
					GLMesh::FACE& face = mesh->Face(j);

					vec3d r0 = T.LocalToGlobal(to_vec3d(mesh->Node(face.n[0]).r));
					vec3d r1 = T.LocalToGlobal(to_vec3d(mesh->Node(face.n[1]).r));
					vec3d r2 = T.LocalToGlobal(to_vec3d(mesh->Node(face.n[2]).r));

					Triangle tri = { r0, r1, r2 };
					if (IntersectTriangle(ray, tri, q))
					{
//						if ((ShowPlaneCut() == false) || (q.point.x * a[0] + q.point.y * a[1] + q.point.z * a[2] + a[3] > 0))
						{
							double distance = ray.direction * (q.point - ray.origin);
							if ((closestPart == 0) || ((distance >= 0.0) && (distance < minDist)))
							{
								GFace* gface = po->Face(face.pid);
								int pid = gface->m_nPID[0];
								GPart* part = po->Part(pid);
								if (part->IsVisible() && ((part->IsSelected() == false) || (m_bctrl)))
								{
									closestPart = part;
									minDist = distance;
								}
								else if (gface->m_nPID[1] >= 0)
								{
									pid = gface->m_nPID[1];
									part = po->Part(pid);
									if (part->IsVisible() && ((part->IsSelected() == false) || (m_bctrl)))
									{
										closestPart = part;
										minDist = distance;
									}
								}
								else if (gface->m_nPID[2] >= 0)
								{
									pid = gface->m_nPID[2];
									part = po->Part(pid);
									if (part->IsVisible() && ((part->IsSelected() == false) || (m_bctrl)))
									{
										closestPart = part;
										minDist = distance;
									}
								}
							}
						}
					}
				}
			}
		}
	}

	return closestPart;
}

void CGLView::HighlightPart(int x, int y)
{
	GPart* closestPart = PickPart(x, y);
	if (closestPart != nullptr) GLHighlighter::SetActiveItem(closestPart);
	else GLHighlighter::SetActiveItem(nullptr);
}

GLScene* CGLView::GetActiveScene()
{
	CGLDocument* doc = m_pWnd->GetGLDocument();
	if (doc) return doc->GetScene();
	return nullptr;
}

GLCamera* CGLView::GetCamera()
{
	GLScene* scene = GetActiveScene();
	if (scene) return &scene->GetCamera();
	return nullptr;
}

void CGLView::UpdateScene()
{
	GLScene* scene = GetActiveScene();
	scene->Update();
	update();
}

GObject* CGLView::GetActiveObject()
{
	return m_pWnd->GetActiveObject();
}

vec3d CGLView::PickPoint(int x, int y, bool* success)
{
	GLViewTransform transform(this);

	if (success) *success = false;
	CGLDocument* doc = GetDocument();
	if (doc == nullptr) return vec3d(0,0,0);

	CGLModelScene* scene = dynamic_cast<CGLModelScene*>(GetActiveScene());
	if (scene == nullptr) return vec3d(0, 0, 0);

	GLViewSettings& view = GetViewSettings();

	// if a temp object is available, see if we can pick a point
	GObject* ptmp = m_pWnd->GetCreatePanel()->GetTempObject();
	if (ptmp)
	{
		int S = 4;
		QRect rt(x - S, y - S, 2 * S, 2 * S);

		int nodes = ptmp->Nodes();
		for (int i=0; i<nodes; ++i)
		{
			GNode* node = ptmp->Node(i);
			vec3d r = node->Position();

			vec3d p = transform.WorldToScreen(r);
			if (rt.contains((int)p.x, (int) p.y)) 
			{
				if (success) *success = true;
				return r;
			}
		}
	}

	// convert the point to a ray
	Ray ray = transform.PointToRay(x, y);


	// get the active object
	GLObjectItem* item = scene->GetActiveGLObjectItem();
	GObject* po = (item ? item->GetGObject() : nullptr);
	if (po && po->GetEditableMesh())
	{
		// convert to local coordinates
		Transform T = item->GetTransform();
		vec3d rl = T.GlobalToLocal(ray.origin);
		vec3d nl = T.GlobalToLocalNormal(ray.direction);

		FSMeshBase* mesh = po->GetEditableMesh();
		vec3d q;
		if (FindIntersection(*mesh, rl, nl, q, view.m_snapToNode))
		{
			if (success) *success = true;
			q = T.LocalToGlobal(q);
			return q;
		}
	}
	else
	{
		// pick a point on the grid
		GLGrid& grid = scene->GetGrid();
		vec3d r = grid.Intersect(ray.origin, ray.direction, view.m_snapToGrid);
		if (success) *success = true;

		vec3d p = transform.WorldToScreen(r);

		return r;
	}

	return vec3d(0,0,0);
}

vec3d CGLView::GetPickPosition()
{
	CModelDocument* doc = dynamic_cast<CModelDocument*>(GetDocument());
	if (doc == nullptr) return vec3d(0, 0, 0);
	return Get3DCursor();
}

vec3d CGLView::GetPivotPosition()
{
	if (m_userPivot == false)
	{
		CGLDocument* pdoc = dynamic_cast<CGLDocument*>(GetDocument());
		if (pdoc == nullptr) return vec3d(0,0,0);

		FESelection* ps = pdoc->GetCurrentSelection();
		vec3d r(0, 0, 0);
		if (ps && ps->Size())
		{
			r = ps->GetPivot();
			if (fabs(r.x)<1e-7) r.x = 0;
			if (fabs(r.y)<1e-7) r.y = 0;
			if (fabs(r.z)<1e-7) r.z = 0;
		}

		m_pivot.SetPosition(r);
	}

	return m_pivot.GetPosition();
}

void CGLView::SetPivotPosition(const vec3d& r)
{ 
	m_pivot.SetPosition(r);
	repaint();
}

quatd CGLView::GetPivotRotation()
{
	CGLDocument* doc = dynamic_cast<CGLDocument*>(GetDocument());
	if (doc && (m_coord == COORD_LOCAL))
	{
		FESelection* ps = doc->GetCurrentSelection();
		if (ps) return ps->GetOrientation();
	}

	return quatd(0.0, 0.0, 0.0, 1.0);
}

bool CGLView::GetPivotUserMode() const { return m_userPivot; }
void CGLView::SetPivotUserMode(bool b) { m_userPivot = b; }

void CGLView::RenderTags(QPainter& painter)
{
	GLScene* scene = GetActiveScene();
	if (scene == nullptr) return;

	GLViewTransform viewTransform(this);

	const int MAX_TAGS = 100;
	size_t ntags = scene->Tags();
	if (ntags > MAX_TAGS) return;

	for (int i = 0; i < ntags; i++)
	{
		GLTAG& tag = scene->Tag(i);
		vec3d p = viewTransform.WorldToScreen(tag.r);
		tag.wx = p.x;
		tag.wy = p.y;
	}

	int H = height();

	double dpr = devicePixelRatio();
	painter.setPen(QPen(Qt::white, 2));
	for (int i = 0; i< ntags; i++)
	{
		GLTAG& tag = scene->Tag(i);
		int size = tag.size;
		if (size <= 0) size = 4;
		int x = (int)(tag.wx * dpr);
		int y = (int)(tag.wy * dpr);
		painter.setBrush(toQColor(tag.c));
		painter.drawEllipse(QPoint(x, y), size, size);
	}
	GLViewSettings& vs = GetViewSettings();

	painter.setFont(QFont("Helvetica", (int)(dpr*vs.m_tagFontSize)));
	for (int i = 0; i<ntags; ++i)
	{
		GLTAG& tag = scene->Tag(i);

		int x = (int)(dpr*tag.wx);
		int y = (int)(dpr*tag.wy);
		painter.setPen(Qt::black);

		painter.drawText(x + 3, y - 2, tag.sztag);

		GLColor c = tag.c;
		painter.setPen(QColor::fromRgbF(c.r, c.g, c.b));

		painter.drawText(x + 2, y - 3, tag.sztag);
	}
}

QSize CGLView::GetSafeFrameSize() const
{
	// Report DEVICE pixels in both branches: captured frames come back from the
	// RHI readback at framebuffer resolution, so the encoder must be sized to
	// match. The two branches get there differently, which is what made this
	// inconsistent before:
	//   * width()/height() are Qt's LOGICAL widget size, so they need scaling.
	//   * m_pframe's geometry is ALREADY in device pixels (the constructor runs
	//     pw->scale(dpr) over every GL widget), so it must NOT be scaled again.
	// Scaling the safe frame here while the crop in captureFrameReady() did not
	// is what made the encoder twice the size of the frames fed to it.
	double dpr = devicePixelRatio();
	int cx = (int)(dpr * width());
	int cy = (int)(dpr * height());
	if (m_pframe && m_pframe->visible())
	{
		cx = m_pframe->w();
		cy = m_pframe->h();
	}
	return QSize(cx, cy);
}

void CGLView::LockSafeFrame()
{
	if (m_pframe) m_pframe->SetState(GLSafeFrame::LOCKED);
	repaint();
}

void CGLView::UnlockSafeFrame()
{
	if (m_pframe) m_pframe->SetState(GLSafeFrame::FREE);
	repaint();
}

void CGLView::ToggleFPS()
{
	m_showFPS = !m_showFPS;
}

void CGLView::ToggleMeshLines(bool b)
{
	GLViewSettings& view = GetViewSettings();
	view.m_bmesh = b;
	if (m_menu) m_menu->toggleMeshLines(b);
	update();
}

void CGLView::ToggleGridLines(bool b)
{
	GLViewSettings& view = GetViewSettings();
	view.m_bgrid = b;
	if (m_menu) m_menu->toggleGridLines(b);
	update();
}

void CGLView::ToggleFeatureEdges(bool b)
{
	GLViewSettings& view = GetViewSettings();
	view.m_bfeat = b;
	if (m_menu) m_menu->toggleFeatureEdges(b);
	update();
}

void CGLView::ToggleNormals(bool b)
{
	GLViewSettings& view = GetViewSettings();
	view.m_bnorm = b;
	if (m_menu) m_menu->toggleNormals(b);
	update();
}

void CGLView::ToggleWireframe(bool b)
{
	GLViewSettings& view = GetViewSettings();
	view.m_nrender = (b ? RENDER_WIREFRAME : RENDER_SOLID);
	if (m_menu) m_menu->toggleWireframe(b);
	update();
}
