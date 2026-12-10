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
#include <vector>

//-----------------------------------------------------------------------------
class ValArray
{
public:
	ValArray();

	void clear();

	void create(const std::vector<int>& count, float value = 0.f);

	void reserve(int nitems, int valsPerItem = 1) { m_data.reserve(nitems * valsPerItem); m_index.reserve(nitems + 1); }

	int itemSize(int n) const { return m_index[n + 1] - m_index[n]; }

	// append an item with n values
	void append(int n);

	float value(int item, int index) const { return m_data[m_index[item] + index]; }
	float& value(int item, int index) { return m_data[m_index[item] + index]; }

protected:
	std::vector<int>	m_index;
	std::vector<float>	m_data;
};

