/*This file is part of the FEBio Studio source code and is licensed under the MIT license
listed below.

See Copyright-FEBio-Studio.txt for details.

Copyright (c) 2025 University of Utah, The Trustees of Columbia University in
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
#include "rhiRenderer.h"
#include "rhiUtil.h"
#include "rhiTriMesh.h"
#include "rhiShader.h"
#include <GLLib/GLTexture3D.h>

void GlobalUniformBlock::create(QRhi* rhi)
{
	m_ub.create({
		{ rhi::UniformBlock::MAT4, "projectionMatrix" },
		{ rhi::UniformBlock::VEC4, "lightPos" },
		{ rhi::UniformBlock::VEC4, "ambient"},
		{ rhi::UniformBlock::VEC4, "diffuse"},
		{ rhi::UniformBlock::VEC4, "specColor"},
		{ rhi::UniformBlock::VEC4, "clipPlane1"},
		{ rhi::UniformBlock::VEC4, "clipPlane2"},
		{ rhi::UniformBlock::VEC4, "clipPlane3"},
		{ rhi::UniformBlock::VEC4, "clipPlane4"},
		{ rhi::UniformBlock::VEC4, "clipPlane5"},
		{ rhi::UniformBlock::VEC4, "clipPlane6"},
		{ rhi::UniformBlock::VEC2, "viewport"},
		{ rhi::UniformBlock::INT , "lightEnabled"},
		{ rhi::UniformBlock::FLOAT, "pointSize"},
		{ rhi::UniformBlock::FLOAT, "zOffset"}
	});

	m_ub.setVec4(LIGHTSPEC, GLColor::White());
	m_ub.setVec4(LIGHTDIFF, GLColor::White());
	m_ub.setVec4(LIGHTAMB, GLColor(50, 50, 50));
	m_ub.setVec2(VIEWPORT_SIZE, vec2f(1.f, 1.f));
	m_ub.setInt(LIGHTON, 1);
	m_ub.setFloat(POINTSIZE, 1.0f);
	m_ub.setFloat(ZOFFSET, 0.0f);

	m_ubuf.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, m_ub.size()));
	m_ubuf->create();
}

void GlobalUniformBlock::setProjectionMatrix(const QMatrix4x4& pm) { m_ub.setMat4(PROJMATRIX, pm); }

void GlobalUniformBlock::setLightPosition(const vec3f& lp) { m_ub.setVec4(LIGHTPOS, lp); }

void GlobalUniformBlock::setAmbientColor(GLColor c)
{
	float f[4] = { 0.f };
	c.toFloat(f);
	m_ub.setVec4(LIGHTAMB, f[0], f[1], f[2], f[3]);
}

void GlobalUniformBlock::setDiffuseColor(GLColor c)
{
	float f[4] = { 0.f };
	c.toFloat(f);
	m_ub.setVec4(LIGHTDIFF, f[0], f[1], f[2], f[3]);
}

void GlobalUniformBlock::setSpecularColor(GLColor c) 
{ 
	float f[4] = { 0.f };
	c.toFloat(f);
	m_ub.setVec4(LIGHTSPEC, f[0], f[1], f[2], f[3]);
}
void GlobalUniformBlock::setClipPlane(int n, const float f[4]) 
{ 
	if (n >= 0 && n < rhi::MAX_CLIP_PLANES)
		m_ub.setVec4(CLIPPLANE1 + n, f[0], f[1], f[2], f[3]);
}

void GlobalUniformBlock::setLightEnabled(bool b)
{
	m_ub.setInt(LIGHTON, b ? 1 : 0);
}

void GlobalUniformBlock::setPointSize(float s)
{
	if (s < 1.0f) s = 1.0f;
	m_ub.setFloat(POINTSIZE, s);
}

void GlobalUniformBlock::setZOffset(float z)
{
	if (z < 0.0f) z = 0.0f;
	m_ub.setFloat(ZOFFSET, z);
}

void GlobalUniformBlock::setViewportSize(int w, int h)
{
	m_ub.setVec2(VIEWPORT_SIZE, vec2f((float)w, (float)h));
}

void GlobalUniformBlock::update(QRhiResourceUpdateBatch* u)
{
	u->updateDynamicBuffer(m_ubuf.get(), 0, m_ub.size(), m_ub.data());
}

void CanvasUniformBlock::create(QRhi* rhi)
{
	m_ub.create({
		{ rhi::UniformBlock::VEC2, "viewport" }
		});

	m_ubuf.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, m_ub.size()));
	m_ubuf->create();
}

void CanvasUniformBlock::setViewPort(const vec2f& vp)
{
	m_ub.setVec2(0, vp);
}

void CanvasUniformBlock::update(QRhiResourceUpdateBatch* u)
{
	u->updateDynamicBuffer(m_ubuf.get(), 0, m_ub.size(), m_ub.data());
}

rhiRenderer::rhiRenderer(QRhi* rhi, QRhiSwapChain* sc, QRhiRenderPassDescriptor* rp) : m_rhi(rhi), m_sc(sc), m_rp(rp), m_tex1D(rhi)
{
}

rhiRenderer::~rhiRenderer()
{
	clearCache();
}

void rhiRenderer::init()
{
	m_initialUpdates = m_rhi->nextResourceUpdateBatch();

	// prep 1D texture
	QImage img(QSize(1024, 1), QImage::Format_RGBA8888);
	img.fill(Qt::white);
	m_tex1D.create(img);

	// create global uniform (used by several shaders)
	m_global.create(m_rhi);

	// create all render passes
	m_solidPass.reset(new TwoPassSolidRenderPass(m_rhi));
	m_solidPass->create(m_sc, m_global.get(), &m_tex1D);

	m_solidOverlayPass.reset(new SolidRenderPass(m_rhi));
	m_solidOverlayPass->setDepthTest(false);
	m_solidOverlayPass->create(m_sc, m_global.get());

	m_linePass.reset(new LineRenderPass(m_rhi));
	m_linePass->create(m_sc, m_global.get(), &m_tex1D);

	m_lineOverlayPass.reset(new LineRenderPass(m_rhi));
	m_lineOverlayPass->setDepthTest(false);
	m_lineOverlayPass->create(m_sc, m_global.get(), &m_tex1D);

	m_wideLinePass.reset(new WideLineRenderPass(m_rhi));
	m_wideLinePass->create(m_sc, m_global.get(), &m_tex1D);

	m_wideLineOverlayPass.reset(new WideLineRenderPass(m_rhi));
	m_wideLineOverlayPass->setDepthTest(false);
	m_wideLineOverlayPass->create(m_sc, m_global.get(), &m_tex1D);

	m_pointPass.reset(new PointRenderPass(m_rhi));
	m_pointPass->create(m_sc, m_global.get());

	m_pointOverlayPass.reset(new PointRenderPass(m_rhi));
	m_pointOverlayPass->setDepthTest(false);
	m_pointOverlayPass->create(m_sc, m_global.get());

	m_overlay2DPass.reset(new OverlayRenderPass(m_rhi));
	m_overlay2DPass->create(m_sc);

	// create the canvas pass (for rendering fps)
	m_canvasPass.reset(new CanvasRenderPass(m_rhi));
	m_canvasPass->create(m_sc);

	// disable this pass by default
	m_canvasPass->enable(false);

	// background rendering pass
	m_gradientPass.reset(new GradientRenderPass(m_rhi));
	m_gradientPass->create(m_sc);

	// reset timing
	timing.m_tic = timing.m_toc = steady_clock::now();
}

void rhiRenderer::clearCache()
{
	if (m_solidPass) m_solidPass->clearCache();
	if (m_solidOverlayPass) m_solidOverlayPass->clearCache();
	if (m_linePass ) m_linePass ->clearCache();
	if (m_lineOverlayPass) m_lineOverlayPass->clearCache();
	if (m_wideLinePass) m_wideLinePass->clearCache();
	if (m_wideLineOverlayPass) m_wideLineOverlayPass->clearCache();
	if (m_pointPass) m_pointPass->clearCache();
	if (m_pointOverlayPass) m_pointOverlayPass->clearCache();
	for (auto& it : m_volumeRenderPass) it.second->clearCache();
}

QSize rhiRenderer::pixelSize() const
{
	return m_sc->surfacePixelSize();
}

int rhiRenderer::surfaceWidth() const { return pixelSize().width(); }
int rhiRenderer::surfaceHeight() const { return pixelSize().height(); }

GLRenderStats rhiRenderer::GetRenderStats() const
{
	// update cache count
	GLRenderStats stats = GLRenderEngine::GetRenderStats();

	stats.cachedObjects = 0;
	stats.cachedObjects += m_solidPass->cachedMeshes();
	stats.cachedObjects += m_solidOverlayPass->cachedMeshes();
	stats.cachedObjects += m_linePass->cachedMeshes();
	stats.cachedObjects += m_lineOverlayPass->cachedMeshes();
	stats.cachedObjects += m_wideLinePass->cachedMeshes();
	stats.cachedObjects += m_wideLineOverlayPass->cachedMeshes();
	stats.cachedObjects += m_pointPass->cachedMeshes();
	stats.cachedObjects += m_pointOverlayPass->cachedMeshes();

	for (auto& it : m_volumeRenderPass)
	{
		if (it.second->isEnabled())
			stats.cachedObjects += it.second->cachedMeshes();
	}

	// note that at this point, nothing has actually been uploaded yet.
	// so this reflects the total of the last frame. 
	stats.dataUploadSize = rhi::Mesh::uploadedBytes;

	return stats;
}

void rhiRenderer::clearUnusedCache()
{
	m_solidPass->clearUnusedCache();
	m_solidOverlayPass->clearUnusedCache();
	m_linePass->clearUnusedCache();
	m_lineOverlayPass->clearUnusedCache();
	m_wideLinePass->clearUnusedCache();
	m_wideLineOverlayPass->clearUnusedCache();
	m_pointPass->clearUnusedCache();
	m_pointOverlayPass->clearUnusedCache();

	for (auto& it : m_volumeRenderPass) it.second->clearUnusedCache();

	// clear unused volume render passes (if any)
	for (auto it = m_volumeRenderPass.begin(); it != m_volumeRenderPass.end(); )
	{
		if (!it->second->isEnabled())
			it = m_volumeRenderPass.erase(it);
		else
			++it;
	}
}

void rhiRenderer::deleteCachedMesh(GLMesh* gm)
{
	m_solidPass->removeCachedMesh(gm);
	m_solidOverlayPass->removeCachedMesh(gm);
	m_linePass->removeCachedMesh(gm);
	m_lineOverlayPass->removeCachedMesh(gm);
	m_wideLinePass->removeCachedMesh(gm);
	m_wideLineOverlayPass->removeCachedMesh(gm);
	m_pointPass->removeCachedMesh(gm);
	m_pointOverlayPass->removeCachedMesh(gm);

	for (auto& it : m_volumeRenderPass) it.second->removeCachedMesh(gm);
}

void rhiRenderer::setClearColor(const GLColor& c)
{
	m_clearColor = QColor(c.r, c.g, c.b, c.a);
}

void rhiRenderer::setBackgroundGradient(const GLColor& c1, const GLColor& c2, GradientType grad)
{
	if (m_rhi->isYUpInNDC() || (grad == GradientType::VERTICAL))
		m_gradientPass->setColorGradient(c1, c2, (int)grad);
	else
		m_gradientPass->setColorGradient(c2, c1, (int)grad);
}

QMatrix4x4 rhiRenderer::modelViewMatrix() const
{
	gl::Matrix4 m = currentTransform();
	return QMatrix4x4(
		m[0][0], m[0][1], m[0][2], m[0][3],
		m[1][0], m[1][1], m[1][2], m[1][3],
		m[2][0], m[2][1], m[2][2], m[2][3],
		m[3][0], m[3][1], m[3][2], m[3][3]
	);
}

void rhiRenderer::setLightPosition(unsigned int n, const vec3f& lp)
{
	QVector4D pos = modelViewMatrix() * QVector4D(lp.x, lp.y, lp.z, 0);
	m_light = vec3f(pos.x(), pos.y(), pos.z());
}

void rhiRenderer::setLightSpecularColor(unsigned int lightIndex, const GLColor& col)
{
	m_global.setSpecularColor(col);
}

void rhiRenderer::setLightAmbientColor(unsigned int lightIndex, const GLColor& col)
{
	m_global.setAmbientColor(col);
}

void rhiRenderer::setLightDiffuseColor(unsigned int lightIndex, const GLColor& col)
{
	m_global.setDiffuseColor(col);
}

void rhiRenderer::setLightEnabled(unsigned int lightIndex, bool b)
{
	m_global.setLightEnabled(b);
}

void rhiRenderer::setPointSize(float s)
{
	if (s < 1.f) s = 1.f;
	m_pointSize = s;
	m_global.setPointSize(s);
}

void rhiRenderer::setLineWidth(float w)
{
	if (w < 1.f) w = 1.f;
	m_lineWidth = w;
}

void rhiRenderer::setProjection(double fov, double fnear, double far)
{
	m_projMatrix = m_rhi->clipSpaceCorrMatrix();
	double W = m_viewport[2];
	double H = m_viewport[3];
	double ar = (H == 0 ? 1 : W / H);
	m_projMatrix.perspective(fov, ar, fnear, far);
	zNear = fnear;
	zFar = far;
	isOrtho = false;
}

void rhiRenderer::setOrthoProjection(double left, double right, double bottom, double top, double fnear, double far)
{
	m_projMatrix = m_rhi->clipSpaceCorrMatrix();
	m_projMatrix.ortho(left, right, bottom, top, fnear, far);
	zNear = fnear;
	zFar = far;
	isOrtho = true;
}

void rhiRenderer::setMaterial(GLMaterial::Type matType, GLColor c, GLMaterial::DiffuseMap map, bool frontOnly)
{
	m_currentMat.type = matType;
	m_currentMat.diffuseMap = map;
	m_currentMat.frontOnly = frontOnly;
	m_currentMat.diffuse = m_currentMat.ambient = c;
	m_currentMat.specular = GLColor(0, 0, 0);
	m_currentMat.reflection = 0;
	m_currentMat.shininess = 0;
	m_currentMat.opacity = (double)c.a / 255.0;

	if (map == GLMaterial::TEXTURE_1D)
	{
		m_currentMat.ambient = GLColor::Black();
	}
}

void rhiRenderer::setColor(GLColor c)
{
	m_currentMat.diffuse = c;
	GLRenderEngine::setColor(c);
}

void rhiRenderer::setMaterial(const GLMaterial& mat)
{
	m_currentMat = mat;
	if (!useEnvMap)
	{
		m_currentMat.reflection = 0.0;
	}
}

void rhiRenderer::renderGMesh(const GLMesh& mesh, bool cacheMesh)
{
	if (mesh.Faces() == 0) return;

	rhi::SubMesh* pm = nullptr;
	if (m_currentMat.diffuseMap == GLMaterial::TEXTURE_3D)
	{
		if (currentVolumePass)
		{
			rhi::Mesh* rm = currentVolumePass->addGLMesh(mesh, cacheMesh);
			if (rm) pm = currentVolumePass->getSubMesh(*rm, -1);
			if (pm) currentVolumePass->addRenderItem(pm, m_currentMat, m_clipPlaneMask, modelViewMatrix());
		}
	}
	else if (m_currentMat.type == GLMaterial::OVERLAY)
	{
		rhi::Mesh* rm = m_solidOverlayPass->addGLMesh(mesh, cacheMesh);
		if (rm) pm = m_solidOverlayPass->getSubMesh(*rm, -1);
		if (pm) m_solidOverlayPass->addRenderItem(pm, m_currentMat, m_clipPlaneMask, modelViewMatrix());
	}
	else
	{
		rhi::Mesh* rm = m_solidPass->addGLMesh(mesh, cacheMesh);
		if (rm) pm = m_solidPass->getSubMesh(*rm, -1);
		if (pm) m_solidPass->addRenderItem(pm, m_currentMat, m_clipPlaneMask, modelViewMatrix(), m_frontFace == FrontFace::CLOCKWISE);
	}

	if (pm)
	{
		m_stats.triangles += (pm->vertexCount / 3); // 3 vertices per triangle
	}
}

void rhiRenderer::renderGMesh(const GLMesh& mesh, int surfId, bool cacheMesh)
{
	if (mesh.Faces() == 0) return;

	rhi::SubMesh* pm = nullptr;
	if ((m_currentMat.type == GLMaterial::OVERLAY) || ((m_currentMat.type == GLMaterial::HIGHLIGHT)))
	{
		rhi::Mesh* rm = m_solidOverlayPass->addGLMesh(mesh, cacheMesh);
		if (rm) pm = m_solidOverlayPass->getSubMesh(*rm, surfId);
		if (pm) m_solidOverlayPass->addRenderItem(pm, m_currentMat, m_clipPlaneMask, modelViewMatrix(), m_frontFace == FrontFace::CLOCKWISE);
	}
	else
	{
		rhi::Mesh* rm = m_solidPass->addGLMesh(mesh, cacheMesh);
		if (rm) pm = m_solidPass->getSubMesh(*rm, surfId);
		if (pm) m_solidPass->addRenderItem(pm, m_currentMat, m_clipPlaneMask, modelViewMatrix(), m_frontFace == FrontFace::CLOCKWISE);
	}

	if (pm)
	{
		m_stats.triangles += (pm->vertexCount / 3); // 3 vertices per triangle
	}
}

// The point size and line width are specified in logical (device-independent) pixels.
// These functions convert them to physical pixels, so that points and lines appear
// the same size on standard and high-DPI (e.g. Retina) displays.
float rhiRenderer::pixelPointSize() const
{
	float s = (float)(m_pointSize * (m_dpr > 0 ? m_dpr : 1.0));
	return (s < 1.f ? 1.f : s);
}

float rhiRenderer::pixelLineWidth() const
{
	float w = (float)(m_lineWidth * (m_dpr > 0 ? m_dpr : 1.0));
	return (w < 1.f ? 1.f : w);
}

rhi::MeshRenderPass* rhiRenderer::linePass(bool wide, bool overlay)
{
	if (wide) return (overlay ? m_wideLineOverlayPass.get() : m_wideLinePass.get());
	return (overlay ? m_lineOverlayPass.get() : m_linePass.get());
}

void rhiRenderer::renderGMeshEdges(const GLMesh& mesh, bool cacheMesh)
{
	if (mesh.Edges() == 0) return;

	// Lines wider than one pixel are rendered as screen-aligned quads,
	// since most graphics backends do not support wide line primitives.
	const float lineWidth = pixelLineWidth();
	const bool wide = (lineWidth > 1.f);
	const bool overlay = (m_currentMat.type == GLMaterial::OVERLAY);

	rhi::MeshRenderPass* pass = linePass(wide, overlay);

	rhi::SubMesh* lineMesh = nullptr;
	rhi::Mesh* rm = pass->addGLMesh(mesh, cacheMesh);
	if (rm) lineMesh = pass->getSubMesh(*rm, -1);
	if (lineMesh)
	{
		rhi::MeshRenderItem* item = pass->addRenderItem(lineMesh, m_currentMat, m_clipPlaneMask, modelViewMatrix());
		if (item) { item->lineWidth = lineWidth; item->depthBias = m_depthBias; }

		m_stats.lines += (lineMesh->vertexCount / (wide ? 6 : 2)); // vertices per edge
	}
}

void rhiRenderer::renderGMeshEdges(const GLMesh& mesh, int partition, bool cacheMesh)
{
	if (mesh.Edges() == 0) return;

	// Lines wider than one pixel are rendered as screen-aligned quads,
	// since most graphics backends do not support wide line primitives.
	const float lineWidth = pixelLineWidth();
	const bool wide = (lineWidth > 1.f);
	const bool overlay = (m_currentMat.type == GLMaterial::OVERLAY);

	rhi::MeshRenderPass* pass = linePass(wide, overlay);

	rhi::SubMesh* lineMesh = nullptr;
	rhi::Mesh* rm = pass->addGLMesh(mesh, cacheMesh);
	if (rm) lineMesh = pass->getSubMesh(*rm, partition);
	if (lineMesh)
	{
		rhi::MeshRenderItem* item = pass->addRenderItem(lineMesh, m_currentMat, m_clipPlaneMask, modelViewMatrix());
		if (item) { item->lineWidth = lineWidth; item->depthBias = m_depthBias; }

		m_stats.lines += (lineMesh->vertexCount / (wide ? 6 : 2)); // vertices per edge
	}
}

void rhiRenderer::renderGMeshNodes(const GLMesh& mesh, bool cacheMesh)
{
	if (mesh.Nodes() == 0) return;

	PointRenderPass* pass = (m_currentMat.type == GLMaterial::OVERLAY ? m_pointOverlayPass.get() : m_pointPass.get());

	rhi::SubMesh* pointMesh = nullptr;
	rhi::Mesh* rm = pass->addGLMesh(mesh, cacheMesh);
	if (rm) pointMesh = pass->getSubMesh(*rm, -1);
	if (pointMesh)
	{
		rhi::MeshRenderItem* item = pass->addRenderItem(pointMesh, m_currentMat, m_clipPlaneMask, modelViewMatrix());
		if (item) { item->pointSize = pixelPointSize(); item->depthBias = m_depthBias; }

		m_stats.points += pointMesh->vertexCount / 6; // six vertices per point sprite
	}
}

void rhiRenderer::setTexture(GLTexture1D& tex)
{
	if (tex.DoUpdate())
	{
		// update texture data
		QImage img(tex.Size(), 1, QImage::Format_RGBA8888);
		for (int i = 0; i < tex.Size(); ++i)
		{
			GLColor c = tex.sample((float)i / (tex.Size() - 1.f));
			img.setPixelColor(i, 0, QColor(c.r, c.g, c.b, c.a));
		}
		m_tex1D.setImage(img);
		tex.Update(false);
	}
}

void rhiRenderer::setTexture(GLTexture3D& tex)
{
	currentVolumePass = nullptr;
	auto it = m_volumeRenderPass.find(&tex);
	if (it == m_volumeRenderPass.end())
	{
		auto [it, inserted] = m_volumeRenderPass.emplace(&tex, std::make_unique<VolumeRenderPass>(m_rhi));
		it->second->create(m_sc, m_global.get());
		currentVolumePass = it->second.get();
	}
	else
	{
		currentVolumePass = it->second.get();
	}

	if (currentVolumePass)
	{
		currentVolumePass->setTexture3D(tex);
		currentVolumePass->enable(true);
	}
}

void rhiRenderer::setClipPlane(unsigned int n, const double* v)
{
	if (n < rhi::MAX_CLIP_PLANES)
	{
		// Transform to eye coordinates
		QVector4D N(v[0], v[1], v[2], 0);
		QMatrix4x4 modelView = modelViewMatrix();
		QVector4D Np = modelView * N;
		// TODO: Do I need transpose of modelView?
		double v3 = v[3] - (modelView(0,3) * Np[0] + modelView(1,3) * Np[1] + modelView(2,3) * Np[2]);

		m_clipPlane[n].plane[0] = Np[0];
		m_clipPlane[n].plane[1] = Np[1];
		m_clipPlane[n].plane[2] = Np[2];
		m_clipPlane[n].plane[3] = v3;
	}
}

void rhiRenderer::enableClipPlane(unsigned int n)
{
	if (n < rhi::MAX_CLIP_PLANES)
	{
		m_clipPlaneMask |= (1 << n);
	}
}

void rhiRenderer::disableClipPlane(unsigned int n)
{
	if (n < rhi::MAX_CLIP_PLANES)
	{
		m_clipPlaneMask &= ~(1 << n);
	}
}

unsigned int rhiRenderer::SetEnvironmentMap(const CRGBAImage& img)
{
	return m_solidPass->setEnvironmentMap(img);
}

void rhiRenderer::ActivateEnvironmentMap(unsigned int mapid)
{
	useEnvMap = true;
}

void rhiRenderer::DeactivateEnvironmentMap(unsigned int mapid)
{
	useEnvMap = false;
}

void rhiRenderer::useOverlayImage(bool b)
{
	m_useOverlay = b;
}

void rhiRenderer::showFPS(bool b)
{
	m_canvasPass->enable(b);
}

void rhiRenderer::setOverlayImage(const QImage& img)
{
	m_overlay2DPass->setImage(img);
}

void rhiRenderer::setTriadInfo(const QMatrix4x4& m, QRhiViewport vp)
{
	m_overlay2DPass->m_overlayVP = vp;
	m_overlay2DPass->m_overlayVM = m;
}

void rhiRenderer::showTriad(bool b)
{
	m_overlay2DPass->enable(b);
}

void rhiRenderer::start()
{
	GLRenderEngine::start();

	// start by setting all meshes as inactive
	m_solidPass->reset();
	m_solidOverlayPass->reset();
	m_linePass->reset();
	m_lineOverlayPass->reset();
	m_wideLinePass->reset();
	m_wideLineOverlayPass->reset();
	m_pointPass->reset();
	m_pointOverlayPass->reset();
	for (auto& it : m_volumeRenderPass) it.second->reset();

	// we also disable all volume renderers
	for (auto& it : m_volumeRenderPass) it.second->enable(false);

	// reset point size and line width to defaults
	m_pointSize = 1.f;
	m_lineWidth = 1.f;
	m_depthBias = true;

	// reset matrices
	resetTransform();
	m_projMatrix.setToIdentity();

	// default viewport is entire view
	QSize size = m_sc->currentPixelSize();
	m_viewport = { 0, 0, float(size.width()), float(size.height()) };
}

void rhiRenderer::TimingInfo::update()
{
	m_toc = steady_clock::now();
	time_point<steady_clock> toc = steady_clock::now();
	double sec = duration_cast<dseconds>(m_toc - m_tic).count();
	totalSec += sec;
	if (totalSec > 0)
	{
		m_frame++;
		double fps = 1.0 / sec; // instanteneous FPS
		m_fps = m_frame / totalSec; // average FPS
		if (m_frame  >= 50)
		{
			m_fpsMin = m_fpsMax = fps;
			m_frame = 0;
			totalSec = 0;
		}
		else
		{
			if (fps < m_fpsMin) m_fpsMin = fps;
			if (fps > m_fpsMax) m_fpsMax = fps;
		}
	}
	m_tic = m_toc;
}

void rhiRenderer::finish()
{
	// reset the mesh data upload size
	rhi::Mesh::uploadedBytes = 0;

	timing.update();

	QRhiResourceUpdateBatch* resourceUpdates = m_rhi->nextResourceUpdateBatch();

	if (m_initialUpdates) {
		resourceUpdates->merge(m_initialUpdates);
		m_initialUpdates->release();
		m_initialUpdates = nullptr;
	}

	QRhiCommandBuffer* cb = m_sc->currentFrameCommandBuffer();

	float zrange = fabs(zFar - zNear);
	float dz = 0.f; 
	if (isOrtho)
		dz = 1e-8 * zrange;
	else 
		dz = 2e-5 * zrange;

	// set global properties
	m_global.setLightPosition(m_light);
	for (int i = 0; i < rhi::MAX_CLIP_PLANES; ++i)
	{
		m_global.setClipPlane(i, m_clipPlane[i].plane);
	}
	m_global.setProjectionMatrix(m_projMatrix);
	m_global.setZOffset(dz);
	m_global.setViewportSize(m_viewport[2], m_viewport[3]);
	m_global.update(resourceUpdates);

	// update textures
	m_tex1D.update(resourceUpdates);

	// update solid mesh data
	m_solidPass->update(resourceUpdates);
	m_solidOverlayPass->update(resourceUpdates);

	for (auto& it : m_volumeRenderPass)
	{
		if (it.second->isEnabled())
			it.second->update(resourceUpdates);
	}

	// update line mesh data
	m_linePass->update(resourceUpdates);
	m_lineOverlayPass->update(resourceUpdates);

	// update wide line mesh data
	m_wideLinePass->update(resourceUpdates);
	m_wideLineOverlayPass->update(resourceUpdates);

	// update point mesh data
	m_pointPass->update(resourceUpdates);

	// update overlay point mesh data
	m_pointOverlayPass->update(resourceUpdates);

	// update fps indicator
	if (m_canvasPass->isEnabled())
	{
		m_canvasPass->setFPS(timing.m_fps, timing.m_fpsMin, timing.m_fpsMax);
		m_canvasPass->update(resourceUpdates);
	}

	// update background pass
	m_gradientPass->update(resourceUpdates);

	// overlay stuff
	if (m_useOverlay)
	{
		m_overlay2DPass->setLightPosition(m_light);
		m_overlay2DPass->update(resourceUpdates);

		// render into overlay
		cb->beginPass(m_overlay2DPass->renderTarget(), Qt::red, {1.0f, 0}, resourceUpdates);
		{
			// Draw the triad
			if (m_overlay2DPass->isEnabled()) m_overlay2DPass->drawTriad(cb);
		}
		cb->endPass();

		// resourceUpdates is automatically released by beginPass, so allocate a new one
		resourceUpdates = m_rhi->nextResourceUpdateBatch();
	}

	// start the rendering pass
	cb->beginPass(m_sc->currentFrameRenderTarget(), m_clearColor, { 1.0f, 0 }, resourceUpdates);
	{
		// set the viewport 
		cb->setViewport({ m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3] });

		// draw the background first
		m_gradientPass->draw(cb);

		// render solid meshes
		m_solidPass->draw(cb);

		// render line meshes
		m_linePass->draw(cb);
		m_wideLinePass->draw(cb);

		// render point meshes
		m_pointPass->draw(cb);

		// render overlay solid meshes
		m_solidOverlayPass->draw(cb);

		// render overlay line meshes
		m_lineOverlayPass->draw(cb);
		m_wideLineOverlayPass->draw(cb);

		// render overlay point meshes
		m_pointOverlayPass->draw(cb);

		// render volume meshes
		for (auto& it : m_volumeRenderPass)
		{
			if (it.second->isEnabled())
				it.second->draw(cb);
		}

		// render fps indicator
		if (m_canvasPass->isEnabled())
			m_canvasPass->draw(cb);

		// render overlay
		if (m_useOverlay)
		{
			m_overlay2DPass->draw(cb);
		}
	}
	cb->endPass();

	if (captureNextFrame)
	{
		captureNextFrame = false;

		QRhiReadbackDescription rbDesc;

		static QRhiReadbackResult rbResult;  // must stay alive until callback fires
		rbResult.completed = [this]() {
			qDebug() << "Readback done! Size:" << rbResult.pixelSize
				<< "Bytes:" << rbResult.data.size();

			int W = rbResult.pixelSize.width();
			int H = rbResult.pixelSize.height();

			const uchar* pixels = reinterpret_cast<const uchar*>(rbResult.data.constData());
			QImage img;
			
			if (rbResult.format == QRhiTexture::RGBA8)
				img = QImage(pixels, W, H, QImage::Format_RGBA8888);
			else if (rbResult.format == QRhiTexture::BGRA8)
				img = QImage(pixels, W, H, QImage::Format_RGBA8888).rgbSwapped();

			emit this->captureFrameReady(img);
			};

		// --- Enqueue the readback on a resource update batch ---
		QRhiResourceUpdateBatch* u = m_rhi->nextResourceUpdateBatch();
		u->readBackTexture(rbDesc, &rbResult);

		// Commit the batch. You must pass the batch to the command buffer so QRhi
		// will process it. There are two common ways:
		//  - pass it to beginPass/endPass (typical): pass as the resourceUpdates parameter
		//  - or call cb->resourceUpdate(u) when not inside a pass.
		//
		// In this example we already ended the pass, so submit the batch directly:
		cb->resourceUpdate(u);
	}
}
