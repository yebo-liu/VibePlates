/* $Id$ */

/**
 * \file 
 * $Revision$
 * $Date$ 
 * 
 * Copyright (C) 2007 The University of Sydney, Australia
 * Modified for VibePlates by Yebo Liu (Curtin University), 2026.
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

#include "AboutDialog.h"
#include "LicenseDialog.h"

#include "global/License.h"  // the copyright string macro
#include "global/Version.h"

#include "gui/AppIdentity.h"
#include "gui/Dialogs.h"

#include "model/Gpgim.h"
#include "model/GpgimVersion.h"


GPlatesQtWidgets::AboutDialog::AboutDialog(
		GPlatesGui::Dialogs &dialogs,
		QWidget *parent_):
	GPlatesDialog(
			parent_,
			Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::MSWindowsFixedSizeDialogHint),
	d_license_dialog_ptr(new LicenseDialog(this))
{
	setupUi(this);

	QObject::connect(button_License, SIGNAL(clicked()),
			d_license_dialog_ptr, SLOT(show()));

	using namespace GPlatesGui::AppIdentity;

	setWindowTitle(tr("About %1").arg(APPLICATION_NAME));

	// Application name and version, then the GPlates version it is based on and the GPGIM version.
	label_GPlates->setText(QString("%1 %2").arg(APPLICATION_NAME, GPlatesGlobal::Version::get_VibePlates_version()));
	const QString gpgim_version_string = GPlatesModel::Gpgim::instance().get_version().get_version_string();
	label_GPGIM_version->setTextFormat(Qt::RichText);
	label_GPGIM_version->setText(
			tr("Based on GPlates %1<br/>GPlates Geological Information Model: %2")
				.arg(GPlatesGlobal::Version::get_GPlates_version())
				.arg(gpgim_version_string));

	label_subtitle->setTextFormat(Qt::RichText);
	label_subtitle->setText(
			tr("%1<br/><small>Built with Claude Code and designed to be driven by AI agents</small>")
				.arg(TAGLINE));

	// Links to the fork, the GPlates website and the GPlates source.
	const QString link("<a href=\"%1\">%2</a>");
	label_website->setTextFormat(Qt::RichText);
	label_website->setText(
			QString("%1 &nbsp;&middot;&nbsp; %2 &nbsp;&middot;&nbsp; %3")
				.arg(link.arg(FORK_REPOSITORY_URL, tr("%1 on GitHub").arg(APPLICATION_NAME)))
				.arg(link.arg(GPLATES_WEBSITE_URL, "www.gplates.org"))
				.arg(link.arg(GPLATES_REPOSITORY_URL, tr("GPlates on GitHub"))));

	// Copyright box: the fork's changes and credits first, then the GPlates copyright (unchanged).
	// (A read-only QTextEdit does not open links, so the addresses are plain text here.)
	QString gplates_copyright = GPlatesGlobal::License::get_html_copyright_string();
	gplates_copyright.remove("<html><body>").remove("</body></html>");
	const QString copyright = QString(
			"<html><body>"
			"<b>%1</b><br/>"
			"%2 (the changes %1 makes to GPlates)<br/>"
			"Author: %3, Curtin University. Built with Claude Code.<br/>"
			"%1 is free software, distributed under the GNU General Public License, version 2 "
			"(see License). Source: %4<br/>"
			"<br/>"
			"%1 is an unofficial fork of GPlates and is not endorsed by the GPlates team. "
			"GPlates is developed by the GPlates team (%5, source %6). "
			"If you use %1 in published work, please cite GPlates.<br/>"
			"<br/>"
			"<b>GPlates</b><br/>"
			"%7"
			"</body></html>")
			.arg(APPLICATION_NAME)
			.arg(QString(COPYRIGHT).replace("(C)", "&copy;"))
			.arg(AUTHOR)
			.arg(FORK_REPOSITORY_URL)
			.arg(GPLATES_WEBSITE_URL)
			.arg(GPLATES_REPOSITORY_URL)
			.arg(gplates_copyright);
	text_Copyright->setHtml(copyright);
}
