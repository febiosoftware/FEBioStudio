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
#include "rhiRenderPass.h"
#include "rhiMesh.h"
#include <cstdint>

namespace rhi {

	class MeshList
	{
		struct Entry
		{
			unsigned int gluid = 0; // The UID of the GLMesh that was used to create this mesh
			rhi::Mesh* mesh = nullptr;
		};

	public:
		using Container = std::list<Entry>;

	public:
		MeshList() {}

		size_t size() const { return meshList.size(); }

		Container::iterator begin() { return meshList.begin(); }
		Container::iterator end() { return meshList.end(); }

		Container::iterator find(unsigned int uid)
		{
			return std::find_if(begin(), end(), [=](const auto& item) { return (item.gluid == uid); });
		}

		void push_back(unsigned int uid, rhi::Mesh* rm)
		{
			meshList.push_back({ uid, rm});
		}

		bool empty() const { return meshList.empty(); }

		void clear() { meshList.clear(); }

		Container::iterator erase(Container::iterator it) { return meshList.erase(it); }

		Container::iterator back() { return --meshList.end(); }

	private:
		Container meshList;
	};

	// specialized class for render passes that use meshes
	class MeshRenderPass : public RenderPass
	{
	public:
		MeshRenderPass(QRhi* rhi) : RenderPass(rhi) {}

		void reset();

		void clearCache();

		void clearUnusedCache();

		void removeCachedMesh(const GLMesh* mesh);

		size_t cachedMeshes() const { return m_meshList.size(); }

	public:
		rhi::Mesh* addGLMesh(const GLMesh& mesh, bool cacheMesh);

		rhi::SubMesh* getSubMesh(rhi::Mesh& mesh, int subMeshIndex = -1);

		MeshRenderItem* addRenderItem(rhi::SubMesh* subMesh, const GLMaterial& mat, uint32_t clipMask, const QMatrix4x4& mvMatrix, bool invertFaces = false);

		void update(QRhiResourceUpdateBatch* u) override;

		void draw(QRhiCommandBuffer* cb) override;

		void drawMeshItems(QRhiCommandBuffer* cb);

	public:
		virtual rhi::Mesh* newMesh(const GLMesh* mesh) = 0;

		virtual rhi::MeshShaderResource* createShaderResource() = 0;

	protected:
		std::unique_ptr<QRhiGraphicsPipeline> m_pl;
		rhi::MeshList m_meshList;

		std::vector<MeshRenderItem> m_renderItems;
		std::vector<std::unique_ptr<MeshShaderResource>> m_sr; // shader resource pool
		size_t m_srSize = 0; // size of the shader resource pool
	};
}
