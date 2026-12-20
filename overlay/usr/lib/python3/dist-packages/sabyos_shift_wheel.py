"""Shift + mouse wheel side scrolling for sabyOS Qt apps.

Import install_shift_wheel and call it with the QApplication object.
When the user holds Shift and turns the mouse wheel, the nearest horizontal
scroll bar moves left or right. Plain wheel scrolling is unchanged.
"""
from PyQt5 import QtCore, QtGui, QtWidgets
from PyQt5.QtCore import Qt


def _scroll_area_at(obj):
    widget = obj if isinstance(obj, QtWidgets.QWidget) else None
    if widget is None:
        widget = QtWidgets.QApplication.widgetAt(QtGui.QCursor.pos())
    while widget is not None:
        if isinstance(widget, QtWidgets.QAbstractScrollArea):
            bar = widget.horizontalScrollBar()
            if bar is not None and bar.maximum() > bar.minimum():
                return widget
        widget = widget.parentWidget()
    return None


class _ShiftWheelFilter(QtCore.QObject):
    def eventFilter(self, obj, event):
        if event.type() != QtCore.QEvent.Wheel:
            return False
        mods = event.modifiers()
        delta = event.angleDelta()
        horizontal = delta.x()
        if (mods & Qt.ShiftModifier) and delta.y() != 0:
            horizontal = delta.y()
        elif horizontal == 0:
            return False
        area = _scroll_area_at(obj)
        if area is None:
            return False
        bar = area.horizontalScrollBar()
        step = int(horizontal * 0.45)
        if step == 0:
            step = 120 if horizontal > 0 else -120
        bar.setValue(bar.value() - step)
        event.accept()
        return True


def install_shift_wheel(app):
    """Install the Shift+wheel filter on a QApplication."""
    flt = _ShiftWheelFilter(app)
    app.installEventFilter(flt)
    app._sabyos_shift_wheel_filter = flt
    return flt
