#ifndef CHEADER_SENEPOLYGON_H
#define CHEADER_SENEPOLYGON_H

#include <Plot/Map/IMapPolygon.h>
#include <Inner/ImplMapSceneGeometry.hpp>

class CMapPolygon:public ImplMapSceneGeometry<IMapPolygon>
{
public:
    CONSTRUCTOR(CMapPolygon,ImplMapSceneGeometry<IMapPolygon>)

    /**
     * @brief 预检绘制依赖
     */
    bool PrepareDependencies();
};

#endif // CSENEPOLYGON_H
