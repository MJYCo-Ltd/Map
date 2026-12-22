#ifndef CMAPNODEFACTORY_H
#define CMAPNODEFACTORY_H
#include <QObject>
#include <Inner/PluginLoader.h>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>

class ISceneNode;
class ISceneGraph;
class IOsgSceneNode;

/**
 * @brief 判断节点是否可以删除
 */
struct CanDeleteNode
{
    int nTimes{};
    ISceneNode* pSceneNode{};
    IOsgSceneNode* pOsgNode{};
    bool bReady{};
    bool bRetiring{};
};

class CMapNodeFactory:public QObject
{
    Q_OBJECT
public:
    CMapNodeFactory(ISceneGraph* pSceneGraph);
    ~CMapNodeFactory();

    /**
     * @brief 根据类型创建节点
     * @param 接口名称
     * @return
     */
    ISceneNode* CreateSceneNode(const std::string &sInterface);

    /**
     * @brief 删除不再使用的地图节点
     */
    void DeleteNoUseSceneNode();

    /**
     * @brief 初始化工厂
     */
    void InitFactory();

    /**
     * @brief 添加场景节点
     * @param pNode
     */
    bool InsertNode(ISceneNode* pNode);

    /**
     * @brief 根据模型ID获取模型
     * @param unPickID
     * @return
     */
    ISceneNode* FindNodeByID(unsigned int unPickID);

protected:
    /**
     * @brief 定时处理
     */
    void timerEvent(QTimerEvent *);
private:
    int   m_nTimerID{-1};
    ISceneGraph* m_pSceneGraph{};
    bool m_bCollecting{};
    bool m_bClosing{};
    std::mutex m_nodesMutex;
    unsigned m_activeFinds{};

    typedef ISceneNode* (*pCreateNodeFun)(ISceneGraph*,const std::string&);
    ScenePlugins::Catalog<pCreateNodeFun> m_plugins;
    std::list<CanDeleteNode> m_allCreateNode;            /// 所有的节点
    std::unordered_map<ISceneNode*,std::list<CanDeleteNode>::iterator> m_nodeIndex;
};

#endif // CMAPNODEFACTORY_H
