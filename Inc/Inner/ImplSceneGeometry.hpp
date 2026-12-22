#ifndef IMPL_SCENE_GEOMETRY_H
#define IMPL_SCENE_GEOMETRY_H

#include <Inner/ImplSceneShape.hpp>
#include <Plot/SceneShape/IGeometry.h>
#include <vector>

/**
 *  实现ISceneGeomerty所有的接口
 */
template <typename T>
class ImplSceneGeometry:public ImplSceneShape<T>
{
public:
    CONSTRUCTOR(ImplSceneGeometry,ImplSceneShape<T>)

    ~ImplSceneGeometry() override
    {
        ImplSceneGeometry<T>::PrepareForRemoval();
    }

    void PrepareForRemoval() override
    {
        this->BeginRemoval();
        if(this->m_bRemovalPrepared)
        {
            return;
        }
        this->CloseDealPoint();
        ImplSceneShape<T>::PrepareForRemoval();
    }

    /**
     * @brief增加一个点
     */
    void AddPoint(int nIndex, const ScenePos &rScenePos)
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        const size_t index = nIndex <= 0 ? 0 :
            (static_cast<size_t>(nIndex) < m_allPoints.size() ?
                 static_cast<size_t>(nIndex) : m_allPoints.size());
        m_allPoints.insert(m_allPoints.begin()+index,rScenePos);
        PointsChanged();
    }

    void AddPoint(const ScenePos& rScenePos)
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        m_allPoints.push_back(rScenePos);
        PointsChanged();
    }

    /**
     * @brief 移除一个点
     * @return
     */
    bool RemovePoint(int nIndex)
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        if(nIndex<0 || static_cast<size_t>(nIndex) >= m_allPoints.size())
        {
            return(false);
        }

        m_allPoints.erase(m_allPoints.begin()+nIndex);
        PointsChanged();
        return(true);
    }

    /**
     * @brief更新点
     * @return
     */
    bool UpdatePoint(int nIndex, const ScenePos &rPos)
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        if(nIndex<0 || static_cast<size_t>(nIndex) >= m_allPoints.size())
        {
            return(false);
        }

        m_allPoints[nIndex] = rPos;
        PointsChanged();
        return(true);
    }

    /**
     * @brief 一次设置多个点
     */
    void SetMultPos(const std::vector<ScenePos> & vAllPoints)
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        if(vAllPoints.empty() && m_allPoints.empty())
        {
            return;
        }
        m_allPoints = vAllPoints;
        PointsChanged();
    }

    /**
     * @brief 获取位置点
     * @return
     */
    std::vector<ScenePos> GetMulPos() const
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        return m_allPoints;
    }

    /**
     * @brief 获取个数
     * @return
     */
    int GetCount()const
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        return static_cast<int>(m_allPoints.size());
    }

    /**
     * @brief GetPoint
     * @return
     */
    ScenePos GetPoint(int nIndex) const
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        if(nIndex<0 || static_cast<size_t>(nIndex) >= m_allPoints.size())
        {
            return ScenePos();
        }
        return m_allPoints[nIndex];
    }

    /**
     * @brief 清空所有的点
     */
    void Clear()
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        if(!m_allPoints.empty())
        {
            m_allPoints.clear();
            PointsChanged();
        }
    }

    /**
     * @brief 外部调用强制更新
     */
    void NeedUpdate()
    {
        std::lock_guard<std::mutex> lock(this->m_propertyMutex);
        PointsChanged();
    }

protected:
    void PointsChanged()
    {
        m_bCountChanged = true;
        this->ShapeChanged();
    }

    void CaptureFrameProperties() override
    {
        ImplSceneShape<T>::CaptureFrameProperties();
        m_frameCountChanged = std::exchange(m_bCountChanged,false);
        if(m_frameDealPointRegistration != T::m_dealPointRegistration)
        {
            m_frameDealPointRegistration = T::m_dealPointRegistration;
            m_frameDealPoint = m_frameDealPointRegistration ?
                        std::make_shared<ObserverList<DealPoint>::Batch>(
                            m_frameDealPointRegistration->Snapshot()) : nullptr;
            m_frameCountChanged = true;
        }
        if(m_frameCountChanged)
        {
            m_framePoints = m_allPoints;
        }
    }

    /**
     * @brief 更新点信息
     */
    virtual void UpdateVetrix()
    {
        int nIndex{0};
        const std::vector<ScenePos>& vSourcePos = m_framePoints;

        if(m_frameDealPoint)
        {
            /// 首先通知形状更改，查看是否需要进行修改
            m_frameDealPoint->Notify([](DealPoint* point)
            {
                point->ShapeChanged();
            });

            std::vector<ScenePos> vAllConverdPos(vSourcePos.size());
            bool converted = false;
            m_frameDealPoint->Notify([&](DealPoint* point)
            {
                converted = point->Conversion(vSourcePos,vAllConverdPos);
            });
            if(converted &&
               vAllConverdPos.size() == vSourcePos.size())
            {
                ImplSceneShape<T>::m_pVertexArray->resize(vSourcePos.size());
                ImplSceneShape<T>::m_pNormals->resize(vSourcePos.size());

                osg::Vec3 vPos;
                for(auto one : vAllConverdPos)
                {
                    ImplSceneShape<T>::m_pVertexArray->at(nIndex).set(one.dX,one.dY,one.dZ);
                    vPos.set(one.dX,one.dY,one.dZ);
                    vPos.normalize();
                    ImplSceneShape<T>::m_pNormals->at(nIndex).set(vPos);
                    ++nIndex;
                }

                return;
            }
        }

        /// 不更改的
        {
            ImplSceneShape<T>::m_pVertexArray->resize(vSourcePos.size());
            ImplSceneShape<T>::m_pNormals->resize(vSourcePos.size());
            osg::Vec3 vPos;
            for(auto one : vSourcePos)
            {
                vPos.set(one.dX,one.dY,one.dZ);
                ImplSceneShape<T>::m_pVertexArray->at(nIndex).set(one.dX,one.dY,one.dZ);
                vPos.normalize();
                ImplSceneShape<T>::m_pNormals->at(nIndex).set(vPos);
                ++nIndex;
            }
        }
    }

    void UpdateShape()
    {
        if(m_frameCountChanged)
        {
            UpdateVetrix();
            if(m_pDrawArrays.valid())
            {
                m_pDrawArrays->setCount(ImplSceneShape<T>::m_pVertexArray->size());
            }
        }
    }
protected:
    bool                     m_bCountChanged{false};
    bool                     m_frameCountChanged{false};
    std::vector<ScenePos>     m_allPoints;
    std::vector<ScenePos>     m_framePoints;
    std::shared_ptr<ObserverList<DealPoint>> m_frameDealPointRegistration;
    std::shared_ptr<ObserverList<DealPoint>::Batch> m_frameDealPoint;
    osg::ref_ptr<osg::DrawArrays> m_pDrawArrays;
};

#endif // IMPL_SCENE_SHAPE_H
