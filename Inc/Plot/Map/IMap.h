#ifndef INTERFACE_MAP_HEARDER_H
#define INTERFACE_MAP_HEARDER_H

#include <list>
#include <mutex>
#include <string>
#include <SceneGraph/ISceneGroup.h>
#include <Plot/Map/MapType.h>

/**
 * @brief 如果图层名称是中文
 *        将采用 utf-8编码
 */
typedef std::list<std::string> MapLayers;


class ISpaceEnv;
struct IMapMessageObserver;
class IMapLayer;

/**
 * @brief 地图节点
 */
class IMap:public ISceneGroup
{
public:
    CONSTRUCTOR(IMap,ISceneGroup)

    /**
     * @brief 通过文件初始化地图
     * @param sFileName 文件路径
     * @param bRef      是否是相对路径
     * @param bRefresh  仅本次请求强制重读资源
     * @return 同步加载及校验成功并已受理；下一帧生效，失败保留原地图和合法候选
     */
    virtual bool LoadUserMap(const std::string& sFileName,bool bRef=true,bool bRefresh=false)=0;

    /**
     * @brief 转换成IMap类型的节点
     */
    IMap* AsIMap(){return(this);}

    /**
     * @brief 注册消息
     */
    virtual void SubMessage(IMapMessageObserver* pMsgObr)=0;

    /**
     * @brief 取消注册消息
     */
    virtual void UnSubMessage(IMapMessageObserver* pMsgObr)=0;

    /**
     * @brief 坐标转换
     * @param 屏幕x轴坐标
     * @param 屏幕y轴坐标
     * @param 地理坐标 [度 度 米]
     * @param 转换类型 0表示从屏幕坐标转换成地理坐标，1表示由地理坐标转换成屏幕坐标
     * @return
     */
    virtual bool ConvertCoord(int&, int&, ScenePos&, short)=0;

    /**
     * @brief 获取指定位置的高程
     * @param fLon 经度 [deg][-180~180]
     * @param fLat 纬度 [deg][-90~90]
     * @return
     */
    virtual float GetHeight(float fLon, float fLat)=0;

    /**
     * @brief 获取地图图层
     * @return
     */
    virtual MapLayers GetMapLayers() const =0;

    /**
     * @brief 切换指定图层的最新请求可见状态，下一帧生效
     * @param  要控制的图层名称
     */
    virtual void SetLayerVisible(const std::string&)=0;

    /**
     * @brief 请求指定图层显示或隐藏，下一帧生效；同名业务层优先
     * @param sLayerName 图层名称；为空、不存在或不支持显隐时无操作
     * @param visible true 显示，false 隐藏
     */
    virtual void SetLayerVisible(const std::string& sLayerName,bool visible)=0;

    /**
     * @brief 创建一个图层
     * @return
     */
    virtual IMapLayer* CreateLayer(const std::string&)=0;

    /**
     *  动态加载地图
     * */
    virtual void addExternMapLayerLoadPath(int, const std::string&){}

    /**
     *  动态删除地图
     * */
    virtual void removeExternMapLayer(const std::string&){}

    /**
     * @brief 移除图层
     * @return
     */
    virtual bool RemoveLayer(IMapLayer*&)=0;
    virtual bool RemoveLayer(const std::string& sLayerName)=0;
    /**
     * @brief 清空所有的图层
     */
    virtual void ClearLayers()=0;

    /**
     * @brief 请求切换默认地图，下一帧生效；用户地图模式通过 LoadUserMap 替换
     */
    virtual void ChangeMapType(MapType)=0;
    /// 返回已生效类型；无地图或用户地图均为 MAP_USER，不表示实际维度。
    virtual MapType GetMapType()const=0;

    /**
     * @brief 获取地惯系节点
     * @return
     */
    virtual ISpaceEnv* GetSpaceEnv()=0;

    /**
     * @brief 开启/关闭 地球自转
     * @attention 默认开启
     */
    virtual void SetEarthSelfRotate(bool)=0;

    /**
     * @brief 设置大气层是否显示
     */
    virtual void SetShowAtmosphere(bool)=0;

    /**
     * @brief 设置黑夜的颜色
     */
    virtual void SetNightColor(const SceneColor&)=0;

    /**
     * @brief 获取世界坐标
     */
    virtual void GetXYZ(double dLon,double dLat,double dHeight,double& x,double& y ,double&z) =0;
    /**
     * @brief 获取地理坐标
     */
    virtual void GetPOS(double x,double y,double z,double& dLon,double& dLat ,double&dHeight  ) =0;

    /**
     * 设置锁定视角
     */
    virtual void SetLockView(bool) =0;

    /**
     * @brief 设置视角
     */
    virtual void SetViewPos(const ScenePos& ) =0;
    /**
     * @brief 更新时间
     * @arg   约简儒略日
     */
    void UpdateDate(double dMJD)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        // 即使数值与初值相同，也代表用户显式指定了日期。
        m_hasExplicitDate = true;
        if(dMJD != m_dMJD)
        {
            m_dMJD = dMJD;
            DateChanged();
        }
    }

    virtual double getSimulationTime()=0;

    /**
     * @brief 获取高程信息
     * @return
     */
    virtual double getEvelation(double,double)=0;
protected:
    virtual ~IMap(){}
    // 调用方已持有属性锁，实现只设置本批日期变更标记。
    virtual void DateChanged()=0;
protected:
    bool m_hasExplicitDate{false};
    double m_dMJD{};
};

#endif
