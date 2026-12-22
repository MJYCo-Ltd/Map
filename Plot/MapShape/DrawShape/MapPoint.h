#ifndef H_HEADER_MAP_POINT_H
#define H_HEADER_MAP_POINT_H

#include <Plot/Map/IMapPoint.h>
#include <Inner/ImplMapSceneGeometry.hpp>

class CMapPoint:public ImplMapSceneGeometry<IMapPoint>
{
public:
    CONSTRUCTOR(CMapPoint,ImplMapSceneGeometry<IMapPoint>)

    /**
     * @brief 预检绘制依赖
     */
    bool PrepareDependencies();
};

#endif // H_HEADER_MAP_POINT_H
