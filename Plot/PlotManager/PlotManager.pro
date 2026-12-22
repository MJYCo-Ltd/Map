QT -= gui
TARGET = Plot
TEMPLATE = lib

SDK_CONFIG *= OSG SceneCore OsgExtern Satellite
include($$PWD/../../SoftSDK.pri)

HEADERS += \
    ../../Inc/Inner/PluginLoader.h \
    MapNodeFactory.h \
    PlotManager.h

SOURCES += \
    MapNodeFactory.cpp \
    PlotManager.cpp
