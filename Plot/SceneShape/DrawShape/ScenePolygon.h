#ifndef CSCENEPOLYGON_H
#define CSCENEPOLYGON_H

#include <Plot/SceneShape/IPolygon.h>
#include <Inner/ImplSceneGeometry.hpp>

class CScenePolygon:public ImplSceneGeometry<IPolygon>
{
public:
    CONSTRUCTOR(CScenePolygon,ImplSceneGeometry<IPolygon>)

protected:
    void UpdateVetrix();
    void CreateShape();
    void UpdateShape();
    void DrawChanged(){ShapeChanged();}
protected:
    osg::ref_ptr<osg::DrawArrays> m_pDrawLine;
};

#endif // CSCENEPOLYGON_H
