#ifndef H_HEADER_CSCENELINE_H
#define H_HEADER_CSCENELINE_H

#include <osgEarth/FeatureNode>
#include <Plot/Map/IMapLine.h>
#include <Inner/ImplMapSceneGeometry.hpp>

class CMapLine:public ImplMapSceneGeometry<IMapLine>
{
public:
    CONSTRUCTOR(CMapLine,ImplMapSceneGeometry<IMapLine>)

    /**
     * @brief 预检绘制依赖
     */
    bool PrepareDependencies();

    virtual void Update();
};

#endif // CSCENELINE_H
