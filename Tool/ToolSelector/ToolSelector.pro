QT -= gui
TARGET = Tool
TEMPLATE = lib

SDK_CONFIG *= SceneCore OSG
include($$PWD/../../SoftSDK.pri)

HEADERS += \
    ../../Inc/Inner/PluginLoader.h \
    ../IToolBase.h \
    ToolSelector.h

SOURCES += \
    ToolSelector.cpp
