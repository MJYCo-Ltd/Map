#ifndef PICK_DISPATCH_H
#define PICK_DISPATCH_H

#include <QMetaObject>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>

// 工具在所属线程失效，OSG 线程只在锁内投递带接收者上下文的异步调用。
template<class Receiver>
class PickDispatch : public std::enable_shared_from_this<PickDispatch<Receiver>>
{
public:
    using Delivery = std::function<void()>;
    using Capture = std::function<Delivery(unsigned int,unsigned int)>;

    explicit PickDispatch(Receiver* receiver,Capture capture = {}):
        m_receiver(receiver),m_capture(std::move(capture)){}

    void Invalidate()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_receiver = nullptr;
    }

    void Dispatch(unsigned int id, unsigned int type)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Receiver* receiver = m_receiver;
        if(nullptr == receiver)
            return;

        // 在排队时固定登记身份；失效后不再访问捕获工厂中的业务指针。
        const auto delivery = m_capture ? m_capture(id,type) : Delivery{};
        auto state = this->shared_from_this();
        QMetaObject::invokeMethod(receiver, [state, receiver, id, type, delivery]()
        {
            {
                std::lock_guard<std::mutex> guard(state->m_mutex);
                if(state->m_receiver != receiver)
                    return;
            }
            // 此处与释放工具同属接收者线程，已失效的排队结果直接丢弃。
            if(delivery)
                delivery();
            else
                receiver->HitId(id, type);
        }, Qt::QueuedConnection);
    }

private:
    std::mutex m_mutex;
    Receiver* m_receiver;
    const Capture m_capture;
};

#endif // PICK_DISPATCH_H
