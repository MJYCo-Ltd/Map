TEMPLATE = app
TARGET = NodeFrame
CONFIG -= app_bundle
CONFIG += console
QT += core gui widgets quick
greaterThan(QT_MAJOR_VERSION,5): QT += core5compat

SDK_CONFIG *= OSG OsgExtern Satellite SceneCore ExternShape
include(../../SoftSDK.pri)

DESTDIR = $$OUT_PWD
INCLUDEPATH *= $$PWD/../.. $$PWD/../../SceneCore
win32 {
    NODEFRAME_SDK_BIN = $$clean_path($$NEWGL3PATH/bin)
    write_file($$OUT_PWD/NodeFrame.sdk, NODEFRAME_SDK_BIN)
}

HEADERS += \
    FactoryLifecycle.hpp \
    FactoryValidation.hpp \
    FlashPixels.hpp \
    PixelView.hpp \
    LinePixels.hpp \
    VisualPixels.hpp \
    MemoryImages.hpp \
    ../../Plot/PlotManager/MapNodeFactory.h \
    ../../SceneCore/SceneGraph/QtRender.h \
    ../../SceneCore/SceneGraph/QtViewPort.h \
    ../../SceneCore/Window/Widget/QtOsgWindow.h

SOURCES += \
    main.cpp \
    MapSwitch.cpp \
    QuickLifecycle.cpp \
    ResourceCache.cpp \
    SceneLifecycle.cpp \
    ../../LoadQmlMap/PlotMap.cpp \
    ../../LoadMap/CSimpleLabel.cpp \
    ../../Plot/PlotManager/MapNodeFactory.cpp \
    ../../SceneCore/SceneGraph/SceneGraphManager.cpp \
    ../../SceneCore/SceneGraph/QtSceneGraph.cpp \
    ../../SceneCore/SceneGraph/QtRender.cpp \
    ../../SceneCore/SceneGraph/QtViewPort.cpp \
    ../../SceneCore/SceneGraph/QtViewHud.cpp \
    ../../SceneCore/SceneGraph/MyEarthManipulator.cpp \
    ../../SceneCore/Window/QtWindow.cpp \
    ../../SceneCore/Window/QtFBOWindow.cpp \
    ../../SceneCore/Window/QtEventMap.cpp \
    ../../SceneCore/Window/Widget/QtOsgWindow.cpp \
    ../../Plot/SceneShape/DrawShape/SceneSCone.cpp \
    ../../Plot/SceneShape/DrawShape/SceneLine.cpp \
    ../../Plot/SceneShape/DrawShape/SceneImage.cpp \
    ../../Plot/SceneShape/DrawShape/SceneLabel.cpp \
    ../../Plot/Hud/HudButton.cpp \
    ../../Plot/Hud/HudLayout.cpp \
    ../../Plot/SpaceBackGround/Solar/PlanetModel.cpp \
    ../../SceneCore/SceneGraph/ResourceLod.cpp \
    ../../SceneCore/SceneGraph/ResourceLoadExtern.cpp \
    ../../SceneCore/MyNotify.cpp
