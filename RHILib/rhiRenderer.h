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
#pragma once
#include <GLLib/GLRenderEngine.h>
#include <rhi/qrhi.h>
#include "rhiMesh.h"
#include "rhiRenderPass.h"
#include "rhiPointRenderPass.h"
#include "rhiLineRenderPass.h"
#include "rhiSolidRenderPass.h"
#include "rhiVolumeRenderPass.h"
#include "rhiGradientRenderPass.h"
#include "rhiOverlay.h"
#include "rhiCanvas.h"
#include <cstdint>
#include <chrono>
using namespace std::chrono;
using dseconds = duration<double>;

namespace rhi
{
	constexpr int MAX_CLIP_PLANES = 6;
}

class GlobalUniformBlock
{
public:
	enum { 
		PROJMATRIX, 
		LIGHTPOS, LIGHTAMB, LIGHTDIFF, LIGHTSPEC, 
		CLIPPLANE1, CLIPPLANE2, CLIPPLANE3, CLIPPLANE4, CLIPPLANE5, CLIPPLANE6,
		VIEWPORT_SIZE, LIGHTON, POINTSIZE, ZOFFSET};

public:
	GlobalUniformBlock() {}
	void create(QRhi* rhi);

	QRhiBuffer* get() { return m_ubuf.get(); }

	void update(QRhiResourceUpdateBatch* u);

public:
	void setProjectionMatrix(const QMatrix4x4& pm);
	void setLightPosition(const vec3f& lp);
	void setAmbientColor(GLColor c);
	void setDiffuseColor(GLColor c);
	void setSpecularColor(GLColor c);
	void setClipPlane(int clipPlane, const float f[4]);
	void setLightEnabled(bool b);
	void setPointSize(float s);
	void setZOffset(float z);
	void setViewportSize(int w, int h);

private:
	rhi::UniformBlock m_ub;
	std::unique_ptr<QRhiBuffer> m_ubuf;
};

class rhiRenderer : public QObject, public GLRenderEngine
{
	Q_OBJECT

	struct TimingInfo
	{
		time_point<steady_clock> m_tic;
		time_point<steady_clock> m_toc;
		double m_fps = 0, m_fpsMin = 0, m_fpsMax = 0;
		unsigned int m_frame = 0;
		double totalSec = 0;

		void update();
	};

	struct ClipPlane
	{
		float plane[4] = {0.f, 0.f, 0.f, 0.f};
	};

public:
	rhiRenderer(QRhi* rhi, QRhiSwapChain* sc, QRhiRenderPassDescriptor* rp);
	~rhiRenderer();

	void init();

	void start() override;
	void finish() override;

	// clear all cached resources
	void clearCache();

	// clear cached resources that were not used in the last frame
	void clearUnusedCache();

	void deleteCachedMesh(GLMesh* gm) override;

	QSize pixelSize() const;

	GLRenderStats GetRenderStats() const override;

	int surfaceWidth() const override;
	int surfaceHeight() const override;

public:

	void setProjection(double fov, double fnear, double ffar) override;
	void setOrthoProjection(double left, double right, double bottom, double top, double zNear, double zFar) override;

	void setLightPosition(unsigned int n, const vec3f& lp) override;
	void setLightAmbientColor(unsigned int lightIndex, const GLColor& col) override;
	void setLightDiffuseColor(unsigned int lightIndex, const GLColor& col) override;
	void setLightSpecularColor(unsigned int lightIndex, const GLColor& col) override;
	void setLightEnabled(unsigned int lightIndex, bool b) override;

	void setPointSize(float s) override;
	void setLineWidth(float w) override;

	float pointSize() override { return m_pointSize; }
	float lineWidth() override { return m_lineWidth; }

	void setDepthBiasEnabled(bool b) override { m_depthBias = b; }
	bool depthBiasEnabled() override { return m_depthBias; }

	void setClearColor(const GLColor& c) override;

	void setBackgroundGradient(const GLColor& c1, const GLColor& c2, GradientType grad) override;

	void setMaterial(GLMaterial::Type matType, GLColor c, GLMaterial::DiffuseMap map, bool frontOnly) override;

	void setColor(GLColor c) override;
	void setMaterial(const GLMaterial& mat) override;

	void renderGMesh(const GLMesh& mesh, bool cacheMesh = true) override;
	void renderGMesh(const GLMesh& mesh, int surfId, bool cacheMesh = true) override;

	void renderGMeshEdges(const GLMesh& mesh, bool cacheMesh = true) override;
	void renderGMeshEdges(const GLMesh& mesh, int partition, bool cacheMesh = true) override;

	void renderGMeshNodes(const GLMesh& mesh, bool cacheMesh = true) override;

	void setTexture(GLTexture1D& tex) override;
	void setTexture(GLTexture3D& tex) override;

	void setClipPlane(unsigned int n, const double* v) override;
	void enableClipPlane(unsigned int n) override;
	void disableClipPlane(unsigned int n) override;

	void setCaptureNextFrame(bool b) { captureNextFrame = b; }

	FrontFace frontFace() override { return m_frontFace; }
	void setFrontFace(FrontFace f) override { m_frontFace = f; }

public:
	unsigned int SetEnvironmentMap(const CRGBAImage& img) override;
	void ActivateEnvironmentMap(unsigned int mapid) override;
	void DeactivateEnvironmentMap(unsigned int mapid) override;

public:
	void setOverlayImage(const QImage& img);
	void useOverlayImage(bool b);
	bool useOverlayImage() const { return m_useOverlay; }

	double getFPS() const { return timing.m_fps; }
	void showFPS(bool b);

	void setDPR(double dpr) { m_dpr = dpr; }

	void setTriadInfo(const QMatrix4x4& m, QRhiViewport vp);

	void showTriad(bool b);

private:
	QMatrix4x4 modelViewMatrix() const;

	// returns the render pass that should be used for rendering lines
	rhi::MeshRenderPass* linePass(bool wide, bool overlay);

	// point size and line width in physical pixels (i.e. scaled by the device pixel ratio)
	float pixelPointSize() const;
	float pixelLineWidth() const;

signals:
	void captureFrameReady(QImage img);

private:
	QRhi* m_rhi;
	QRhiSwapChain* m_sc;
	QRhiRenderPassDescriptor* m_rp;

	// timing info
	TimingInfo timing;

	// 3D render passes
	std::unique_ptr<LineRenderPass> m_linePass;
	std::unique_ptr<LineRenderPass> m_lineOverlayPass;
	std::unique_ptr<WideLineRenderPass> m_wideLinePass;
	std::unique_ptr<WideLineRenderPass> m_wideLineOverlayPass;
	std::unique_ptr<PointRenderPass> m_pointPass;
	std::unique_ptr<PointRenderPass> m_pointOverlayPass;
	std::unique_ptr<TwoPassSolidRenderPass> m_solidPass;
	std::unique_ptr<SolidRenderPass> m_solidOverlayPass;

	std::map<GLTexture3D*, std::unique_ptr<VolumeRenderPass>> m_volumeRenderPass;
	VolumeRenderPass* currentVolumePass = nullptr;

	// 2D render passes
	std::unique_ptr<GradientRenderPass> m_gradientPass;
	std::unique_ptr<OverlayRenderPass> m_overlay2DPass;
	std::unique_ptr<CanvasRenderPass> m_canvasPass;

	// global resources
	GlobalUniformBlock m_global;

	// used for submitting updates in init.
	QRhiResourceUpdateBatch* m_initialUpdates = nullptr;

	// textures
	rhi::Texture m_tex1D;

	// matrix stuff
	std::array<float, 4> m_viewport{ 0.f };
	QMatrix4x4 m_projMatrix;
	float zNear = 0.01f;
	float zFar = 100.0f;
	bool isOrtho = false;

	// overlay flag
	bool m_useOverlay = false;

	double m_dpr = 1;

	bool captureNextFrame = false;

private:
	// variables used when creating meshes
	vec3f m_light;
	QColor m_clearColor;
	GLMaterial m_currentMat;
	uint32_t m_clipPlaneMask = 0;
	ClipPlane m_clipPlane[rhi::MAX_CLIP_PLANES];
	bool useEnvMap = false;
	float m_pointSize = 1.f;
	float m_lineWidth = 1.f;
	bool m_depthBias = true;
	FrontFace m_frontFace = FrontFace::COUNTER_CLOCKWISE;
};
