#ifndef CPLOTMAP_H
#define CPLOTMAP_H

#include <memory>
#include <vector>

class ISceneGraph;
class IMap;
class IPlot;
class IMapLayer;
class IMapSceneNode;

class CPlotMap
{
public:
    CPlotMap();

    /**
     * @brief 设置场景图
     * @param pSceneGraph
     */
    void SetSceneGraph(ISceneGraph* pSceneGraph);

    /**
     * @brief 绘制线
     */
    void PlotLine();

    /**
     * @brief 清空图层
     */
    void ClearLayer();
private:
    // 弱身份仅供所属线程检查，不能延长场景、图层或节点寿命。
    ISceneGraph* m_pSceneGraph{};
    IMap* m_pMap{};
    IPlot* m_pPlot{};
    std::weak_ptr<void> m_mapLifetime;
    IMapLayer* m_pLayer{};
    std::weak_ptr<void> m_layerLifetime;
    struct DrawnNode
    {
        IMapSceneNode* node{};
        std::weak_ptr<void> lifetime;
    };
    std::vector<DrawnNode> m_drawnNodes;
    unsigned long long m_drawRevision{};
};

#endif // CPLOTMAP_H
