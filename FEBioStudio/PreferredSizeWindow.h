#pragma once
#include <QMainWindow>
#include <QResizeEvent>
#include <QGuiApplication>
#include <QScreen>

template <class WindowType>
class PreferredSizeWindow : public QMainWindow
{
public:
	PreferredSizeWindow(QWidget* parent = nullptr) : QMainWindow(parent)
	{
		if (m_preferredSize.isValid())
		{
			QScreen* screen = (parent ? QGuiApplication::screenAt(parent->geometry().center()) : nullptr);
			if (!screen) screen = QGuiApplication::primaryScreen();

			if (screen)
			{
				const int margin = 50;
				QSize available = screen->availableGeometry().size();
				if ((m_preferredSize.width() < available.width() - margin) && (m_preferredSize.height() < available.height() - margin))
				{
					resize(m_preferredSize);
				}
			}
		}
	}

	void resizeEvent(QResizeEvent* resizeEvent) override
	{
		QMainWindow::resizeEvent(resizeEvent);
		m_preferredSize = size();
	}

	static QSize preferredSize() { return m_preferredSize; }
	static void setPreferredSize(const QSize& sz) { m_preferredSize = sz; }

protected:
	inline static QSize m_preferredSize;
};
