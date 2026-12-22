#ifndef INCLUDE_HEADER_SCENERENDER_H
#define INCLUDE_HEADER_SCENERENDER_H

#include <osg/OperationThread>
#include <osgViewer/View>
#include <Inner/ThreadSafety/SafetyUniqueList.h>
#include <cstddef>
#include <memory>
#include <mutex>

class RenderQueue;
struct OsgMapState;

/**
 * @brief 每次渲染调用的回调
 */
struct RenderCall
{
private:
    // 登记独立于业务对象存活，旧队列项不会命中同址新对象。
    struct Registration
    {
        explicit Registration(RenderCall* owner):call(owner){}
        std::mutex mutex;
        RenderCall* call;
        unsigned executing{0};
    };

    const std::shared_ptr<Registration> m_registration;
    friend class RenderQueue;

public:
    RenderCall():m_registration(std::make_shared<Registration>(this)){}
    RenderCall(const RenderCall& other):
        m_registration(std::make_shared<Registration>(this)),
        m_bCallOne(other.m_bCallOne){}
    RenderCall& operator=(const RenderCall& other)
    {
        m_bCallOne = other.m_bCallOne;
        return *this;
    }
    virtual ~RenderCall() { Retire(); }

    bool m_bCallOne{true};

    /**
     * @brief 永久失效；返回 false 时所有者须保活并在稍后重查
     * @attention 派生对象析构前主动调用，基类析构仅作兜底
     */
    bool Retire()
    {
        std::lock_guard<std::mutex> lock(m_registration->mutex);
        m_registration->call = nullptr;
        return m_registration->executing == 0;
    }

    /**
     * @brief 每帧调用一次
     */
    virtual void FrameCall(){}
};

/**
 * @brief 多生产者、单渲染消费者的帧回调队列
 */
class RenderQueue
{
public:
    void Add(RenderCall* call)
    {
        if(call == nullptr)
        {
            return;
        }
        // 调用 Add 期间，调用方须持有业务对象的有效生命周期。
        const auto registration = call->m_registration;
        std::lock_guard<std::mutex> lock(m_mutex);
        std::lock_guard<std::mutex> registered(registration->mutex);
        if(!m_closed && registration->call != nullptr)
        {
            m_pending.Add(registration);
        }
    }

    std::size_t Dispatch()
    {
        std::list<std::shared_ptr<RenderCall::Registration>> batch;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if(m_closed || m_dispatching)
            {
                return 0;
            }
            m_pending.TakeAll(batch);
            m_dispatching = true;
        }

        // 异常和重入均不能遗留执行中标志。
        struct DispatchScope
        {
            explicit DispatchScope(RenderQueue& owner):queue(owner){}
            ~DispatchScope()
            {
                std::lock_guard<std::mutex> lock(queue.m_mutex);
                queue.m_dispatching = false;
            }
            RenderQueue& queue;
        } dispatchScope(*this);

        std::size_t executions = 0;
        for(const auto& registration : batch)
        {
            RenderCall* call;
            {
                // 与 Close 共用起跑边界，关闭后不再取得执行权。
                std::lock_guard<std::mutex> lock(m_mutex);
                std::lock_guard<std::mutex> registered(registration->mutex);
                if(m_closed || registration->call == nullptr)
                {
                    continue;
                }
                call = registration->call;
                ++registration->executing;
            }

            struct ExecutionScope
            {
                explicit ExecutionScope(
                    const std::shared_ptr<RenderCall::Registration>& value):
                    registration(value){}
                ~ExecutionScope()
                {
                    std::lock_guard<std::mutex> lock(registration->mutex);
                    --registration->executing;
                }
                std::shared_ptr<RenderCall::Registration> registration;
            } executionScope(registration);

            // 回调期间不持锁，失效方看到执行计数后负责继续保活。
            ++executions;
            call->FrameCall();
            if(!call->m_bCallOne)
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                std::lock_guard<std::mutex> registered(registration->mutex);
                if(!m_closed && registration->call != nullptr)
                {
                    m_pending.Add(registration);
                }
            }
        }
        return executions;
    }

    void Close()
    {
        std::list<std::shared_ptr<RenderCall::Registration>> discarded;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_closed = true;
            m_pending.TakeAll(discarded);
        }
    }

    bool Empty() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        std::vector<std::shared_ptr<RenderCall::Registration>> pending;
        m_pending.Get(pending);
        for(const auto& registration : pending)
        {
            std::lock_guard<std::mutex> registered(registration->mutex);
            if(registration->call != nullptr)
            {
                return false;
            }
        }
        return true;
    }

    bool Contains(const RenderCall* call) const
    {
        if(call == nullptr)
        {
            return false;
        }
        const auto target = call->m_registration;
        std::lock_guard<std::mutex> lock(m_mutex);
        std::vector<std::shared_ptr<RenderCall::Registration>> pending;
        m_pending.Get(pending);
        for(const auto& registration : pending)
        {
            if(registration == target)
            {
                std::lock_guard<std::mutex> registered(registration->mutex);
                return registration->call != nullptr;
            }
        }
        return false;
    }

private:
    mutable std::mutex m_mutex;
    CSafetyUniqueList<std::shared_ptr<RenderCall::Registration>> m_pending;
    bool m_closed{false};
    bool m_dispatching{false};
};

/**
 * @brief 仿真运行控制器
 */
class IRender
{
public:

    /**
     * @brief 添加更新操作
     * @param pUpdate
     */
    virtual void AddUpdateOperation(osg::Operation*)=0;

    /**
     * @brief 重建线程
     * @attention 只有当增加删除视口的才需要调用此方法
     */
    virtual void ResetupThread()=0;

    /**
     * @brief 订阅消息
     */
    virtual void SubMessage(RenderCall*)=0;

    /**
     * @brief 更新所有的渲染消息
     */
    virtual void UpdateRender()=0;
protected:
    virtual ~IRender(){}
public:
    virtual void SyncMapViews(const OsgMapState&) {}
};

#endif
