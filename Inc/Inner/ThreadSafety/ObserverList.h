#ifndef INNER_THREADSAFETY_OBSERVERLIST_H
#define INNER_THREADSAFETY_OBSERVERLIST_H

#include <algorithm>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

// 仅管理登记资格；观察者的所有者须在销毁前退订并保证正在执行的回调退出。
template<class T>
class ObserverList
{
    struct Registration
    {
        explicit Registration(T* value):observer(value){}
        T* const observer;
        bool active{true};
        unsigned int executing{0};
    };

    struct Execution;

    struct State
    {
        std::mutex mutex;
        std::condition_variable changed;
        std::vector<std::shared_ptr<Registration>> registrations;
        Execution* executions{};
        bool closed{false};
    };

    struct Execution
    {
        Execution(const std::shared_ptr<State>& owner,
                  const std::shared_ptr<Registration>& entry):
            state(owner),registration(entry),thread(std::this_thread::get_id()){}

        // 调用方持有 state->mutex；起跑与失效使用同一边界。
        void Enter()
        {
            next = state->executions;
            state->executions = this;
            ++registration->executing;
            entered = true;
        }

        ~Execution()
        {
            if(!entered)
            {
                return;
            }
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                Execution** current = &state->executions;
                while(*current != this)
                {
                    current = &(*current)->next;
                }
                *current = next;
                --registration->executing;
            }
            state->changed.notify_all();
        }

        std::shared_ptr<State> state;
        std::shared_ptr<Registration> registration;
        const std::thread::id thread;
        Execution* next{};
        bool entered{false};
    };

    static bool InCallback(const State& state)
    {
        const auto thread = std::this_thread::get_id();
        for(auto execution = state.executions; execution; execution = execution->next)
        {
            if(execution->thread == thread)
            {
                return true;
            }
        }
        return false;
    }

    static void Prune(State& state)
    {
        auto& registrations = state.registrations;
        registrations.erase(std::remove_if(registrations.begin(),registrations.end(),
            [](const std::shared_ptr<Registration>& registration)
            {
                return !registration->active && registration->executing == 0;
            }),registrations.end());
    }

public:
    class Batch
    {
        friend class ObserverList<T>;

        Batch(std::shared_ptr<State> state,
              std::vector<std::shared_ptr<Registration>> registrations):
            m_state(std::move(state)),m_registrations(std::move(registrations)){}

    public:
        Batch() = default;

        template<class Callback>
        void Notify(Callback&& callback) const
        {
            const auto state = m_state;
            const auto registrations = m_registrations;
            if(!state)
            {
                return;
            }
            for(const auto& registration : registrations)
            {
                Execution execution(state,registration);
                T* observer;
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    if(state->closed || !registration->active)
                    {
                        continue;
                    }
                    observer = registration->observer;
                    execution.Enter();
                }
                // 不保活业务对象；异常退出也由 execution 归还执行资格。
                callback(observer);
            }
        }

    private:
        std::shared_ptr<State> m_state;
        std::vector<std::shared_ptr<Registration>> m_registrations;
    };

    ObserverList():m_state(std::make_shared<State>()){}
    ~ObserverList(){Close();}
    ObserverList(const ObserverList&) = delete;
    ObserverList& operator=(const ObserverList&) = delete;

    bool Add(T* observer,bool duplicateResult = true)
    {
        if(observer == nullptr)
        {
            return false;
        }
        const auto state = m_state;
        std::lock_guard<std::mutex> lock(state->mutex);
        if(state->closed)
        {
            return false;
        }
        Prune(*state);
        for(const auto& registration : state->registrations)
        {
            if(registration->active && registration->observer == observer)
            {
                return duplicateResult;
            }
        }
        state->registrations.push_back(std::make_shared<Registration>(observer));
        return true;
    }

    bool Remove(T* observer)
    {
        if(observer == nullptr)
        {
            return false;
        }
        const auto state = m_state;
        std::unique_lock<std::mutex> lock(state->mutex);
        std::vector<std::shared_ptr<Registration>> removed;
        bool found = false;
        for(const auto& registration : state->registrations)
        {
            if(registration->observer == observer)
            {
                removed.push_back(registration);
                found = found || registration->active;
            }
        }
        for(const auto& registration : removed)
        {
            registration->active = false;
        }
        // 回调内只撤销资格，不等待自身、嵌套回调或相互退订的回调栈。
        // 普通外部线程也会等待已被其他调用撤销、但尚未退出的登记。
        if(!InCallback(*state))
        {
            state->changed.wait(lock,[&removed]()
            {
                for(const auto& registration : removed)
                {
                    if(registration->executing != 0)
                    {
                        return false;
                    }
                }
                return true;
            });
        }
        Prune(*state);
        return found;
    }

    Batch Snapshot() const
    {
        const auto state = m_state;
        std::lock_guard<std::mutex> lock(state->mutex);
        Prune(*state);
        std::vector<std::shared_ptr<Registration>> registrations;
        registrations.reserve(state->registrations.size());
        for(const auto& registration : state->registrations)
        {
            if(registration->active)
            {
                registrations.push_back(registration);
            }
        }
        return Batch(state,std::move(registrations));
    }

    template<class Callback>
    void Notify(Callback&& callback) const
    {
        Snapshot().Notify(std::forward<Callback>(callback));
    }

    void Close()
    {
        const auto state = m_state;
        std::unique_lock<std::mutex> lock(state->mutex);
        state->closed = true;
        for(const auto& registration : state->registrations)
        {
            registration->active = false;
        }
        if(!InCallback(*state))
        {
            state->changed.wait(lock,[&state]()
            {
                return state->executions == nullptr;
            });
        }
        Prune(*state);
    }

private:
    const std::shared_ptr<State> m_state;
};

#endif
