#ifndef CTOOLSELECTOR_H
#define CTOOLSELECTOR_H
#include <algorithm>
#include <list>
#include <functional>
#include <NoQt.h>
#include <Tool/ITool.h>
#include <Inner/PluginLoader.h>
#include <Inner/ThreadSafety/ObserverList.h>
#include "../IToolBase.h"
#include "../IToolPub.h"

class IToolBase;
class CToolSelector:public ITool,public IToolPub
{
public:
    CONSTRUCTOR(CToolSelector,ITool)

    ~CToolSelector() override;

    /**
     * @brief 注册工具
     */
    void RegisterTool();

    /**
     * @brief 获取所有的工具
     * @return
     */
    std::vector<std::string> AllTool()const;

    /**
     * @brief 选择工具和取消工具
     */
    bool SelecteTool(const std::string& sToolID);
    void UnSelecteTool();
    const std::string& CurrentTool(){return(m_sCurrentToolID);}

    /**
     * @brief 订阅消息
     */
    void SubPickMessage(PickMessage* pSub);
    void UnSubPickMessage(PickMessage* pSub);

    /**
     * @brief 点选消息
     */
    void PickID(unsigned int,unsigned int);
    std::function<void()> CapturePickID(unsigned int unID,unsigned int EventType) const
    {
        const auto subscribers = m_listPickMessage.Snapshot();
        return [subscribers,unID,EventType]()
        {
            subscribers.Notify([unID,EventType](PickMessage* observer)
            {
                observer->PickID(unID,EventType);
            });
        };
    }
private:
    ObserverList<PickMessage> m_listPickMessage;
    ScenePlugins::Catalog<pCreateToolFun> m_catalog;
    std::string  m_sCurrentToolID;
    IToolBase *  m_pCurrentTool=nullptr;
};

extern "C"
{
    Q_DECL_EXPORT ITool* CreateToolSelector(ISceneGraph* pSceneGraph);
};
#endif // CTOOLSELECTOR_H
