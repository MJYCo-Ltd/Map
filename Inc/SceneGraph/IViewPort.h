#ifndef INTERFACE_VIEW_PORT_HEARDER_H
#define INTERFACE_VIEW_PORT_HEARDER_H
#include <SceneGraph/ViewType.h>
#include <mutex>
class IViewHud;
class ISceneNode;
class IOsgViewPoint;

/**
 * @brief 视口消息
 */
class IViewPortMessageObserver
{
public:
    virtual ~IViewPortMessageObserver(){}

    /**
     * @brief 视点位置更改
     */
    virtual void EypePos(const ScenePos&){}

    /**
     * @brief 观察点位置
     */
    virtual void LookDir(const ScenePos&){}

    /**
     * @brief 捕获到的照片
     * @attention 指针仅在回调期间有效；需要保留时深拷贝 RGBAData。
     */
    virtual void CaptureImage(const RGBAData*){}
};

/**
 * @brief 视口类
 */
class IViewPort
{
public:
    /// 立体模式
    enum StereoType
    {
        QUAD_BUFFER,
        ANAGLYPHIC,
        HORIZONTAL_SPLIT,
        VERTICAL_SPLIT
    };

    /**
     * @brief 是否开启立体
     */
    void OpenStereo(bool bOpen)
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        if(m_requestedProperties.openStereo != bOpen)
        {
            m_requestedProperties.openStereo=bOpen;
            m_requestedProperties.stereoChanged=true;
        }
    }
    bool IsOpenStereo()const
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        return m_requestedProperties.openStereo;
    }

    /**
     * @brief 设置立体模式
     * @param 立体模式
     */
    void SetStereoMode(StereoType emStereo)
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        if(m_requestedProperties.stereo != emStereo)
        {
            m_requestedProperties.stereo=emStereo;
            m_requestedProperties.stereoChanged=true;
        }
    }
    StereoType GetStereoMode()const
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        return m_requestedProperties.stereo;
    }

    /**
     * @brief 设置跟踪的节点
     * @param 具体的跟踪节点
     */
    virtual void SetTrackNode(ISceneNode* pNode)=0;
    virtual ISceneNode* GetTrackNode()const=0;

    /**
     * @brief 获取视口的屏显控制类
     * @return
     */
    virtual IViewHud* GetHud()=0;

    /**
     * @brief 设置视点位置
     * @param 视点的位置
     * @param 到视点的时间[s]
     */
    virtual void SetViewPoint(const SceneViewPoint&,unsigned int)=0;
    virtual SceneViewPoint GetViewPoint()=0;

	/**
	 * @brief 设置追踪视点
	 */
	virtual void SetTrackViewPoint(const SceneViewPoint&) = 0;

    /**
     * @brief 设置home视点
     */
    void SetHomePoint(const SceneViewPoint& stHomtPoint)
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        if(!m_requestedProperties.homePointExplicit ||
           m_requestedProperties.homePoint != stHomtPoint)
        {
            m_requestedProperties.homePoint=stHomtPoint;
            m_requestedProperties.homePointExplicit=true;
            m_requestedProperties.homePointChanged=true;
        }
    }
    SceneViewPoint GetHomePoint()const
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        return m_requestedProperties.homePoint;
    }

    /**
     * @brief 设置视口大小
     */
    void SetViewPort(const CameraViewPort& stViewPort)
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        if(m_requestedProperties.viewPort != stViewPort)
        {
            m_requestedProperties.viewPort=stViewPort;
            m_requestedProperties.viewPortChanged=true;
        }
    }
    CameraViewPort GetViewPort()const
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        return m_requestedProperties.viewPort;
    }

    /**
     * @brief 设置投影类型
     */
    void SetProjectType(ProjectType emType)
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        if(m_requestedProperties.projectType != emType)
        {
            m_requestedProperties.projectType=emType;
            m_requestedProperties.projectChanged=true;
        }
    }
    ProjectType GetProjectType()const
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        return m_requestedProperties.projectType;
    }

    /**
     * @brief 回到home视点
     */
    virtual void HomeViewPoint()=0;

    /**
     * @brief 订阅消息
     */
    virtual bool SubMessage(IViewPortMessageObserver*)=0;
    virtual bool UnSubMessage(IViewPortMessageObserver*)=0;

    /**
     * @brief 做为OSG的ViewPoint接口
     * @return
     */
    virtual IOsgViewPoint* AsOsgViewPoint(){return(nullptr);}

    /**
     * @brief 控制截图
     */
    virtual void BeginCapture()=0;
    virtual void EndCapture()=0;

    /**
     * @brief 控制拖拽
     */
    virtual void BeginAvoidDrag()=0;
    virtual void EndAvoidDrag()=0;

    /**
     * @brief 设置视口背景颜色
     * @param PortColor
     */
    virtual void SetPortBackColor(const SceneColor& stPortColor)
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        if(m_requestedProperties.backColor != stPortColor)
        {
            m_requestedProperties.backColor=stPortColor;
            m_requestedProperties.backColorChanged=true;
        }
    }
#ifdef NEED_VR
    /**
     * @brief 将视口的内容显示到VR上
     * @return true 打开VR成功 false 表示打开VR失败
     * @attention 失败原因见Log/ 下的log
     */
    virtual bool ShowOnVR()=0;

    /**
     * @brief 关闭VR
     * @return 如果没有打开VR或者关闭VR成功 返回 true
     */
    virtual bool ShutDownVR()=0;
#endif
protected:
    virtual ~IViewPort(){}
protected:
    struct ViewPortProperties
    {
        StereoType stereo{ANAGLYPHIC};
        bool openStereo{false};
        bool stereoChanged{false};
        SceneViewPoint homePoint;
        bool homePointExplicit{false};
        bool homePointChanged{false};
        CameraViewPort viewPort;
        bool viewPortChanged{false};
        ProjectType projectType{Perspective};
        bool projectChanged{false};
        SceneColor backColor;
        bool backColorChanged{false};
    };
    /// 属性和跟踪登记共用一把锁；持锁期间仅复制请求，不调用操作器。
    mutable std::mutex m_trackMutex;
    ViewPortProperties m_requestedProperties;
};

#endif
