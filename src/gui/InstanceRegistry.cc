/* $Id$ */

/**
 * \file
 * Implementation of the cross-process GPlates instance registry.
 *
 * $Revision$
 * $Date$
 *
 * Copyright (C) 2026 The University of Sydney, Australia
 *
 * This file is part of GPlates.
 *
 * GPlates is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License, version 2, as published by
 * the Free Software Foundation.
 *
 * GPlates is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include "InstanceRegistry.h"

#if defined(Q_OS_MACOS)
#include "MacOSWindowUtils.h"
#endif

#include <algorithm>

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

#if defined(Q_OS_UNIX)
#include <errno.h>
#include <signal.h>
#endif


namespace
{
	const char *INSTANCES_SUBDIR = "instances";


	/**
	 * What this process last wrote to its registry entry, so that a rewrite of one part
	 * (the project path, or an extra field such as "agent_channel") keeps the others.
	 */
	struct SelfEntryState
	{
		boost::optional<QString> project_path;
		QJsonObject extra_fields;
	};

	SelfEntryState &
	self_entry_state()
	{
		static SelfEntryState state;
		return state;
	}

	void
	write_self_entry_file();

	bool
	is_pid_alive(
			qint64 pid)
	{
#if defined(Q_OS_UNIX)
		if (pid <= 0)
		{
			return false;
		}
		// kill(pid, 0) probes existence/permission without delivering a signal.
		// Returns 0 if the process exists and we have permission; -1 with
		// errno==ESRCH means "no such process". Other errors (e.g. EPERM)
		// indicate the process *does* exist but is owned by another user;
		// since GPlates instance files live under the user's home dir we
		// will only ever see our own PIDs, but treat EPERM as "alive" to be
		// safe.
		if (::kill(static_cast<pid_t>(pid), 0) == 0)
		{
			return true;
		}
		return (errno != ESRCH);
#else
		Q_UNUSED(pid);
		// Windows/other: assume alive. Stale entries will be ignored at most
		// after the user manually cleans the registry directory.
		return true;
#endif
	}
}


QString
GPlatesGui::InstanceRegistry::registry_directory()
{
	const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	if (base.isEmpty())
	{
		return QString();
	}

	const QString dir_path = base + QDir::separator() + INSTANCES_SUBDIR;
	QDir().mkpath(dir_path);
	return dir_path;
}


QString
GPlatesGui::InstanceRegistry::registry_file_for_pid(
		qint64 pid)
{
	const QString dir = registry_directory();
	if (dir.isEmpty())
	{
		return QString();
	}
	return dir + QDir::separator() + QString::number(pid) + ".json";
}


void
GPlatesGui::InstanceRegistry::write_self_entry(
		const boost::optional<QString> &project_path)
{
	self_entry_state().project_path = project_path;
	write_self_entry_file();
}


void
GPlatesGui::InstanceRegistry::set_self_entry_field(
		const QString &key,
		const QJsonValue &value,
		bool write)
{
	self_entry_state().extra_fields.insert(key, value);
	if (write)
	{
		write_self_entry_file();
	}
}


boost::optional<QJsonObject>
GPlatesGui::InstanceRegistry::read_entry(
		qint64 pid)
{
	if (!is_pid_alive(pid))
	{
		return boost::none;
	}

	QFile file(registry_file_for_pid(pid));
	if (!file.open(QIODevice::ReadOnly))
	{
		return boost::none;
	}
	const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
	if (!doc.isObject())
	{
		return boost::none;
	}
	return doc.object();
}


namespace
{
	void
	write_self_entry_file()
	{
		const qint64 pid = QCoreApplication::applicationPid();
		const QString path = GPlatesGui::InstanceRegistry::registry_file_for_pid(pid);
		if (path.isEmpty())
		{
			return;
		}

		// Preserve the "started_at" timestamp across rewrites so re-ranking is
		// stable when project_path changes mid-session.
		QString started_at;
		{
			QFile existing(path);
			if (existing.exists() && existing.open(QIODevice::ReadOnly))
			{
				const QByteArray bytes = existing.readAll();
				existing.close();
				QJsonParseError err;
				const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
				if (err.error == QJsonParseError::NoError && doc.isObject())
				{
					const QJsonObject obj = doc.object();
					const QJsonValue v = obj.value(QStringLiteral("started_at"));
					if (v.isString())
					{
						started_at = v.toString();
					}
				}
			}
		}
		if (started_at.isEmpty())
		{
			started_at = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
		}

		const SelfEntryState &state = self_entry_state();

		QJsonObject obj = state.extra_fields;
		obj.insert(QStringLiteral("pid"), static_cast<double>(pid));
		obj.insert(QStringLiteral("started_at"), started_at);
		if (state.project_path)
		{
			obj.insert(QStringLiteral("project_path"), state.project_path.get());
		}
		else
		{
			obj.insert(QStringLiteral("project_path"), QJsonValue());
		}

		// Write atomically (temporary file, then rename): other instances scan this directory
		// and delete any entry they cannot parse, so they must never see a half-written file.
		const QJsonDocument doc(obj);
		QSaveFile out(path);
		if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		{
			qWarning() << "InstanceRegistry: failed to write" << path << ":" << out.errorString();
			return;
		}
		out.write(doc.toJson(QJsonDocument::Indented));
		if (!out.commit())
		{
			qWarning() << "InstanceRegistry: failed to write" << path << ":" << out.errorString();
		}
	}
}


void
GPlatesGui::InstanceRegistry::remove_self_entry()
{
	const qint64 pid = QCoreApplication::applicationPid();
	const QString path = registry_file_for_pid(pid);
	if (path.isEmpty())
	{
		return;
	}
	QFile::remove(path);
}


std::vector<GPlatesGui::InstanceRegistry::InstanceInfo>
GPlatesGui::InstanceRegistry::list_running_instances()
{
	std::vector<InstanceInfo> result;

	const QString dir_path = registry_directory();
	if (dir_path.isEmpty())
	{
		return result;
	}

	QDir dir(dir_path);
	const QStringList entries = dir.entryList(
			QStringList() << QStringLiteral("*.json"),
			QDir::Files);

	for (const QString &name : entries)
	{
		const QString full = dir.filePath(name);
		QFile f(full);
		if (!f.open(QIODevice::ReadOnly))
		{
			continue;
		}
		const QByteArray bytes = f.readAll();
		f.close();

		QJsonParseError err;
		const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
		if (err.error != QJsonParseError::NoError || !doc.isObject())
		{
			// Corrupted file; remove so it doesn't keep tripping us up.
			QFile::remove(full);
			continue;
		}
		const QJsonObject obj = doc.object();

		InstanceInfo info;
		info.pid = static_cast<qint64>(obj.value(QStringLiteral("pid")).toDouble(-1));
		info.started_at = obj.value(QStringLiteral("started_at")).toString();
		const QJsonValue pp = obj.value(QStringLiteral("project_path"));
		if (pp.isString() && !pp.toString().isEmpty())
		{
			info.project_path = pp.toString();
		}

		if (info.pid <= 0)
		{
			QFile::remove(full);
			continue;
		}

		if (!is_pid_alive(info.pid))
		{
			QFile::remove(full);
			continue;
		}

		result.push_back(info);
	}

	std::sort(
			result.begin(),
			result.end(),
			[](const InstanceInfo &a, const InstanceInfo &b)
			{
				if (a.started_at != b.started_at)
				{
					return a.started_at < b.started_at;
				}
				return a.pid < b.pid;
			});

	return result;
}


boost::optional<int>
GPlatesGui::InstanceRegistry::current_process_rank()
{
	const qint64 self_pid = QCoreApplication::applicationPid();
	const std::vector<InstanceInfo> instances = list_running_instances();
	for (std::size_t i = 0; i < instances.size(); ++i)
	{
		if (instances[i].pid == self_pid)
		{
			return static_cast<int>(i + 1);
		}
	}
	return boost::none;
}


bool
GPlatesGui::InstanceRegistry::activate_process_by_pid(
		qint64 pid)
{
#if defined(Q_OS_MACOS)
	// Use the native Cocoa NSRunningApplication API (via a small Objective-C++
	// helper) instead of shelling out to osascript. ~10 ms vs ~500 ms — the
	// difference is very noticeable for an interactive shortcut.
	return GPlatesGui::MacOSWindowUtils::activate_process_by_pid(pid);
#else
	Q_UNUSED(pid);
	return false;
#endif
}
