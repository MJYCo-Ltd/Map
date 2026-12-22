#ifndef INNER_PLUGINLOADER_H
#define INNER_PLUGINLOADER_H

#include <ISceneCore.h>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace ScenePlugins
{
namespace Detail
{
inline bool ValidName(const std::string& name)
{
    if(name.empty())
    {
        return false;
    }
    for(unsigned char ch : name)
    {
        if(!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
             (ch >= '0' && ch <= '9') || ch == '_' || ch == '-'))
        {
            return false;
        }
    }
    return true;
}

inline bool Load(QLibrary& library, const QString& path, const std::string& interfaceName)
{
    // QLibrary::fileName() 可能受先前加载别名影响，检查和日志始终使用本次解析的绝对路径。
    if(!QFileInfo(path).isFile())
    {
        qWarning() << "插件文件不存在:" << path
                   << "接口:" << QString::fromStdString(interfaceName);
        return false;
    }
    if(!library.load())
    {
        qWarning() << "插件加载失败:" << path
                   << "接口:" << QString::fromStdString(interfaceName)
                   << library.errorString();
        return false;
    }
    return true;
}
}

template<class Factory>
Factory ResolveMain(const char* baseName, const char* entry)
{
    // 每个新场景按当前运行目录解析主插件。
    const QDir directory(QDir(QString::fromStdString(GetExePath())).absolutePath());
    const QString path = directory.absoluteFilePath(
                QString::fromLatin1(baseName) + QString::fromLatin1(s_sSuffix));
    QLibrary library(path);
    if(!Detail::Load(library,path,entry))
    {
        return nullptr;
    }
    const auto factory = reinterpret_cast<Factory>(library.resolve(entry));
    if(factory == nullptr)
    {
        qWarning() << "主插件缺少导出:" << path << "接口:" << entry
                   << library.errorString();
        library.unload();
        return nullptr;
    }
    // QLibrary 析构不卸载成功模块，保留其他场景及排队回调的代码。
    return factory;
}

template<class Factory>
class Catalog
{
public:
    void Register(const char* category, const char* manifest)
    {
        // 仅首次登记捕获目录；后续登记可重试读取，但不改变路径。
        if(m_manifest.isEmpty())
        {
            const QDir base(QDir(QString::fromStdString(GetExePath())).absolutePath());
            m_directory = QDir(base.absoluteFilePath(
                        QStringLiteral("MapPlugin/") + QString::fromLatin1(category)));
            m_manifest = m_directory.absoluteFilePath(QString::fromLatin1(manifest));
        }
        ReadManifest();
    }

    Factory Resolve(const std::string& interfaceName, const char* createExport)
    {
        if(interfaceName.empty())
        {
            qWarning() << "插件接口为空:" << m_manifest;
            return nullptr;
        }
        if(!m_manifestRead)
        {
            ReadManifest();
        }
        const auto cached = m_factories.find(interfaceName);
        if(cached != m_factories.end())
        {
            return cached->second;
        }
        const auto mapped = m_paths.find(interfaceName);
        if(mapped == m_paths.end() || mapped->second.isEmpty())
        {
            qWarning() << "插件接口未登记或清单映射冲突:" << m_manifest
                       << "接口:" << QString::fromStdString(interfaceName);
            return nullptr;
        }
        const QString path = mapped->second;
        QLibrary library(path);
        if(!Detail::Load(library,path,interfaceName))
        {
            return nullptr;
        }
        typedef bool (*Query)(std::string&);
        const auto query = reinterpret_cast<Query>(library.resolve("QueryInterface"));
        const auto factory = reinterpret_cast<Factory>(library.resolve(createExport));
        if(query == nullptr || factory == nullptr)
        {
            qWarning() << "插件缺少导出:" << path
                       << "接口:" << QString::fromStdString(interfaceName)
                       << "创建导出:" << createExport << library.errorString();
            library.unload();
            return nullptr;
        }
        std::string advertised;
        std::vector<std::string> interfaces;
        // 不持锁调用插件；目录和函数表由所属工厂线程管理。
        if(query(advertised))
        {
            std::istringstream stream(advertised);
            std::string type;
            bool containsRequested = false;
            while(stream >> type)
            {
                interfaces.push_back(type);
                containsRequested = containsRequested || type == interfaceName;
            }
            if(!containsRequested)
            {
                qWarning() << "插件未发布请求接口:" << path
                           << "接口:" << QString::fromStdString(interfaceName);
                library.unload();
                return nullptr;
            }
        }
        else
        {
            // 兼容旧插件：false 表示仅登记本次请求的接口。
            interfaces.push_back(interfaceName);
        }
        for(const auto& type : interfaces)
        {
            const auto explicitPath = m_paths.find(type);
            if(explicitPath != m_paths.end() && explicitPath->second != path)
            {
                continue;
            }
            // 已发布的接口不被其他插件的附带别名覆盖。
            m_factories.emplace(type,factory);
        }
        return factory;
    }

    std::vector<std::string> Interfaces() const
    {
        ReadManifest();
        std::vector<std::string> result;
        for(const auto& one : m_paths)
        {
            if(!one.second.isEmpty())
            {
                result.push_back(one.first);
            }
        }
        return result;
    }

private:
    void ReadManifest() const
    {
        if(m_manifestRead || m_manifest.isEmpty())
        {
            return;
        }
        QFile file(m_manifest);
        if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            qWarning() << "插件清单不可读:" << m_manifest << file.errorString();
            return;
        }
        std::map<std::string,QString> paths;
        unsigned lineNumber = 0;
        while(!file.atEnd())
        {
            QByteArray line = file.readLine();
            ++lineNumber;
            if(lineNumber == 1 && line.startsWith("\xEF\xBB\xBF"))
            {
                line.remove(0,3);
            }
            int comment = line.indexOf('#');
            const int slashComment = line.indexOf("//");
            if(slashComment >= 0 && (comment < 0 || slashComment < comment))
            {
                comment = slashComment;
            }
            if(comment >= 0)
            {
                line.truncate(comment);
            }
            std::istringstream stream(line.toStdString());
            std::string type,name,extra;
            if(!(stream >> type))
            {
                continue;
            }
            if(!(stream >> name) || (stream >> extra) || !Detail::ValidName(name))
            {
                qWarning() << "插件清单行无效:" << m_manifest << lineNumber
                           << "接口:" << QString::fromStdString(type);
                continue;
            }
            const QString path = m_directory.absoluteFilePath(
                        QString::fromStdString(name) + QString::fromLatin1(s_sSuffix));
            const auto existing = paths.find(type);
            if(existing != paths.end() && existing->second != path)
            {
                // 冲突接口不采用任一库，也不允许其他库以别名覆盖。
                existing->second.clear();
                qWarning() << "插件清单映射冲突:" << m_manifest << lineNumber
                           << "接口:" << QString::fromStdString(type);
            }
            else
            {
                paths[type] = path;
            }
        }
        if(file.error() != QFileDevice::NoError)
        {
            qWarning() << "插件清单读取失败:" << m_manifest << file.errorString();
            return;
        }
        m_paths.swap(paths);
        m_manifestRead = true;
    }

    QDir m_directory;
    QString m_manifest;
    mutable bool m_manifestRead{};
    mutable std::map<std::string,QString> m_paths;
    std::map<std::string,Factory> m_factories;
};
}

#endif // INNER_PLUGINLOADER_H
