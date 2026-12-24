#include "input/StreamInput.h"

#include <QQuickWindow>

namespace kumori {

StreamInput::StreamInput(QObject* parent) : QObject(parent) {}
StreamInput::~StreamInput() = default;

void StreamInput::attach(QQuickWindow* window) { m_window = window; }
void StreamInput::setLink(std::shared_ptr<InputLink> link) { m_link = std::move(link); }

void StreamInput::setPicture(const QRectF& rect, const QSize& streamSize)
{
    m_picture = rect;
    m_streamSize = streamSize;
}

void StreamInput::setMenuOpen(bool open) { m_menuOpen = open; }
void StreamInput::typeText(const QString&) {}

} // namespace kumori
