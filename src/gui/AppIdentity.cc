/**
 * \file
 * The application's identity: VibePlates, a fork of GPlates.
 *
 * Copyright (C) 2026 Curtin University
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

#include <QCoreApplication>
#include <QDebug>
#include <QSettings>
#include <QStringList>
#include <QtGlobal>

#include "AppIdentity.h"


namespace
{
	/**
	 * The organisation argument for a QSettings constructor, matching what Qt uses for the
	 * default QSettings: the organisation *domain* on macOS (turned into the reverse-DNS
	 * preferences domain, eg "org.gplates"), the organisation *name* elsewhere.
	 */
	QString
	settings_organization(
			const char *organization_name,
			const char *organization_domain)
	{
#if defined(Q_OS_MACOS)
		Q_UNUSED(organization_name);
		return QString::fromLatin1(organization_domain);
#else
		Q_UNUSED(organization_domain);
		return QString::fromLatin1(organization_name);
#endif
	}


	/**
	 * Whether a key was written by Cocoa rather than by GPlates/VibePlates.
	 *
	 * On macOS the bundle identifier and the Qt preferences domain are the same, so AppKit's own
	 * keys (open-panel state, window frames, ...) sit in the same domain. They neither count as
	 * VibePlates having preferences nor get copied from GPlates.
	 */
	bool
	is_system_key(
			const QString &key)
	{
		return key.startsWith("NS") || key.startsWith("Apple") || key.startsWith("com/apple/");
	}


	/**
	 * The application's own keys: only its own domain/file (no organisation-wide or system-wide
	 * fallbacks - on macOS those include the global domain), without Cocoa's keys.
	 */
	QStringList
	application_keys(
			QSettings &settings)
	{
		settings.setFallbacksEnabled(false);

		QStringList keys;
		for (const QString &key : settings.allKeys())
		{
			if (!is_system_key(key))
			{
				keys.append(key);
			}
		}
		return keys;
	}
}


void
GPlatesGui::AppIdentity::set_application_names()
{
	QCoreApplication::setOrganizationName(SETTINGS_ORGANIZATION_NAME);
	QCoreApplication::setOrganizationDomain(SETTINGS_ORGANIZATION_DOMAIN);
	QCoreApplication::setApplicationName(SETTINGS_APPLICATION_NAME);
}


int
GPlatesGui::AppIdentity::migrate_settings_from_gplates()
{
	// VibePlates' own preferences (the application names have been set).
	QSettings vibeplates_settings;
	if (!application_keys(vibeplates_settings).isEmpty())
	{
		return 0;  // already has preferences (migrated earlier, or used since)
	}

	// GPlates' preferences - opened read-only in effect: nothing is ever written to them.
	QSettings gplates_settings(
			QSettings::NativeFormat,
			QSettings::UserScope,
			settings_organization(GPLATES_SETTINGS_ORGANIZATION_NAME, GPLATES_SETTINGS_ORGANIZATION_DOMAIN),
			GPLATES_SETTINGS_APPLICATION_NAME);
	const QStringList keys = application_keys(gplates_settings);
	if (keys.isEmpty())
	{
		return 0;  // a new user: nothing to copy
	}

	for (const QString &key : keys)
	{
		vibeplates_settings.setValue(key, gplates_settings.value(key));
	}
	vibeplates_settings.sync();

	qDebug() << "Copied" << keys.size() << "preferences from GPlates (" << gplates_settings.fileName()
			<< ") to VibePlates (" << vibeplates_settings.fileName() << ")";

	return keys.size();
}
