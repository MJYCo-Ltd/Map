#ifndef PLOT_NODE_CREATE_H
#define PLOT_NODE_CREATE_H

#include <Plot/IPlot.h>
#include <type_traits>

class IMapPoint;
class IMapLine;
class IMapPolygon;
class IMapPolygon3D;

namespace PlotCreate
{
// 返回借用指针，节点所有权仍属于创建它的工厂。
template <typename T>
T* Node(IPlot* plot,const std::string& name)
{
    if(plot == nullptr)
    {
        return nullptr;
    }
    auto node = dynamic_cast<T*>(plot->CreateSceneNode(name));
    if(node == nullptr)
    {
        return nullptr;
    }
    if constexpr(std::is_same_v<T,IMapPoint>)
    {
        if(node->GetDrawPoint() == nullptr)
        {
            return nullptr;
        }
    }
    else if constexpr(std::is_same_v<T,IMapLine>)
    {
        if(node->GetDrawLine() == nullptr)
        {
            return nullptr;
        }
    }
    else if constexpr(std::is_same_v<T,IMapPolygon> ||
                      std::is_same_v<T,IMapPolygon3D>)
    {
        if(node->GetDrawPolygon() == nullptr)
        {
            return nullptr;
        }
    }
    return node;
}

template <typename T>
T* Group(IPlot* plot,SCENE_GROUP_TYPE type)
{
    if(plot == nullptr)
    {
        return nullptr;
    }
    return dynamic_cast<T*>(plot->CreateSceneGroup(type));
}
}

#endif // PLOT_NODE_CREATE_H
