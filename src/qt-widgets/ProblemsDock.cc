/**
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

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <QAction>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "ProblemsDock.h"

#include "DockLayout.h"
#include "ViewportWindow.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/Reconstruction.h"
#include "app-logic/ReconstructionLayerProxy.h"
#include "app-logic/ReconstructionTree.h"
#include "app-logic/ReviewListIssueProvider.h"

#include "gui/AgentViewCommands.h"
#include "gui/Colour.h"
#include "gui/RotationNavigation.h"

#include "maths/ConstGeometryOnSphereVisitor.h"
#include "maths/FiniteRotation.h"
#include "maths/MultiPointOnSphere.h"
#include "maths/PointOnSphere.h"
#include "maths/PolygonOnSphere.h"
#include "maths/PolylineOnSphere.h"

#include "presentation/ViewState.h"

#include "view-operations/RenderedGeometryCollection.h"
#include "view-operations/RenderedGeometryFactory.h"
#include "view-operations/RenderedGeometryLayer.h"


namespace
{
	// Settings (shared by all instances).
	const char *const SETTINGS_SCAN_FROM = "gplates_cc/problems/scan_from";
	const char *const SETTINGS_SCAN_TO = "gplates_cc/problems/scan_to";      // a number, or "oldest"
	const char *const SETTINGS_SCAN_STEP = "gplates_cc/problems/scan_step";
	//! Also the category of its summary issue (BaselineComparisonProvider).
	const char *const BASELINE_PROVIDER_NAME = "Baseline";

	const char *const SETTINGS_HIDDEN_CATEGORIES = "gplates_cc/problems/hidden_categories";
	const char *const SETTINGS_HIDDEN_SEVERITIES = "gplates_cc/problems/hidden_severities";
	const char *const SETTINGS_REVIEW_LIST_DIR = "gplates_cc/problems/review_list_dir";

	//! Pause after the last reconstruction before issues are re-collected (scrubbing, animation).
	const int COLLECT_DELAY_MS = 300;

	//! Collections slower than this show "Computing…" first.
	const qint64 SLOW_COLLECT_MS = 150;

	//! Most rows listed (a long scan can find many more).
	const int MAX_ROWS = 5000;

	//! Most time steps in one scan.
	const int MAX_SCAN_STEPS = 10000;

	//! Times closer than this are the same time.
	const double TIME_EPSILON = 1e-6;

	enum Column
	{
		COLUMN_PROBLEM,
		COLUMN_CATEGORY,
		COLUMN_PLATE,
		COLUMN_TIME,
		COLUMN_SIZE,
		NUM_COLUMNS
	};

	// Item data: index into the entries (issue rows), or -1 for a time-group row.
	const int ENTRY_INDEX_ROLE = Qt::UserRole;
	const int GROUP_TIME_ROLE = Qt::UserRole + 1;


	QString
	severity_name(
			GPlatesAppLogic::ModelIssue::Severity severity)
	{
		switch (severity)
		{
		case GPlatesAppLogic::ModelIssue::ERROR:
			return QObject::tr("Error");
		case GPlatesAppLogic::ModelIssue::WARNING:
			return QObject::tr("Warning");
		case GPlatesAppLogic::ModelIssue::INFO:
		default:
			return QObject::tr("Info");
		}
	}


	/**
	 * Small severity / verdict icons, drawn (the platform's message-box icons are too big).
	 */
	QIcon
	make_icon(
			const std::function<void (QPainter &)> &draw)
	{
		const qreal ratio = 2.0;
		QPixmap pixmap(QSize(14, 14) * ratio);
		pixmap.setDevicePixelRatio(ratio);
		pixmap.fill(Qt::transparent);
		QPainter painter(&pixmap);
		painter.setRenderHint(QPainter::Antialiasing);
		draw(painter);
		painter.end();
		return QIcon(pixmap);
	}


	const QIcon &
	severity_icon(
			GPlatesAppLogic::ModelIssue::Severity severity)
	{
		static const QIcon error_icon = make_icon(
				[](QPainter &painter)
				{
					painter.setPen(Qt::NoPen);
					painter.setBrush(QColor(220, 50, 47));
					painter.drawEllipse(QRectF(1, 1, 12, 12));
					painter.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap));
					painter.drawLine(QPointF(4.6, 4.6), QPointF(9.4, 9.4));
					painter.drawLine(QPointF(9.4, 4.6), QPointF(4.6, 9.4));
				});
		static const QIcon warning_icon = make_icon(
				[](QPainter &painter)
				{
					QPainterPath triangle;
					triangle.moveTo(7, 1);
					triangle.lineTo(13.4, 12.6);
					triangle.lineTo(0.6, 12.6);
					triangle.closeSubpath();
					painter.setPen(Qt::NoPen);
					painter.setBrush(QColor(232, 168, 0));
					painter.drawPath(triangle);
					painter.setPen(QPen(QColor(40, 30, 0), 1.6, Qt::SolidLine, Qt::RoundCap));
					painter.drawLine(QPointF(7, 5), QPointF(7, 8.4));
					painter.drawPoint(QPointF(7, 10.7));
				});
		static const QIcon info_icon = make_icon(
				[](QPainter &painter)
				{
					painter.setPen(Qt::NoPen);
					painter.setBrush(QColor(38, 120, 210));
					painter.drawEllipse(QRectF(1, 1, 12, 12));
					painter.setPen(QPen(Qt::white, 1.7, Qt::SolidLine, Qt::RoundCap));
					painter.drawPoint(QPointF(7, 4.2));
					painter.drawLine(QPointF(7, 6.4), QPointF(7, 10));
				});

		switch (severity)
		{
		case GPlatesAppLogic::ModelIssue::ERROR:
			return error_icon;
		case GPlatesAppLogic::ModelIssue::WARNING:
			return warning_icon;
		case GPlatesAppLogic::ModelIssue::INFO:
		default:
			return info_icon;
		}
	}


	const QIcon &
	verdict_icon(
			bool accepted)
	{
		static const QIcon accepted_icon = make_icon(
				[](QPainter &painter)
				{
					painter.setPen(QPen(QColor(40, 160, 70), 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
					painter.drawPolyline(QPolygonF() << QPointF(2.5, 7.5) << QPointF(5.6, 10.6) << QPointF(11.5, 3.5));
				});
		static const QIcon rejected_icon = make_icon(
				[](QPainter &painter)
				{
					painter.setPen(QPen(QColor(140, 140, 140), 2.0, Qt::SolidLine, Qt::RoundCap));
					painter.drawLine(QPointF(3.5, 3.5), QPointF(10.5, 10.5));
					painter.drawLine(QPointF(10.5, 3.5), QPointF(3.5, 10.5));
				});
		return accepted ? accepted_icon : rejected_icon;
	}


	//! "120.5" (no trailing zeros).
	QString
	format_time(
			double time)
	{
		QString text = QString::number(time, 'f', 3);
		while (text.contains(QLatin1Char('.')) && (text.endsWith(QLatin1Char('0')) || text.endsWith(QLatin1Char('.'))))
		{
			text.chop(1);
		}
		return text;
	}


	QString
	format_magnitude(
			double magnitude,
			const QString &unit)
	{
		const double size = std::fabs(magnitude);
		const QString number = size >= 100 ? QString::number(magnitude, 'f', 0)
				: size >= 1 ? QString::number(magnitude, 'f', 1)
				: QString::number(magnitude, 'g', 2);
		return unit.isEmpty() ? number : number + QLatin1Char(' ') + unit;
	}


	QString
	format_lat_lon(
			double lat,
			double lon)
	{
		return QObject::tr("%1°%2, %3°%4")
				.arg(QString::number(std::fabs(lat), 'f', 1), lat < 0 ? "S" : "N")
				.arg(QString::number(std::fabs(lon), 'f', 1), lon < 0 ? "W" : "E");
	}


	//! Weighted centre of a geometry (polygons: interior centroid), to centre the view on.
	class GeometryCentre :
			public GPlatesMaths::ConstGeometryOnSphereVisitor
	{
	public:

		boost::optional<GPlatesMaths::PointOnSphere> centre;

		void
		visit_multi_point_on_sphere(
				GPlatesMaths::MultiPointOnSphere::non_null_ptr_to_const_type multi_point_on_sphere) override
		{
			centre = GPlatesMaths::PointOnSphere(multi_point_on_sphere->get_centroid());
		}

		void
		visit_point_on_sphere(
				GPlatesMaths::PointGeometryOnSphere::non_null_ptr_to_const_type point_on_sphere) override
		{
			centre = point_on_sphere->position();
		}

		void
		visit_polygon_on_sphere(
				GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type polygon_on_sphere) override
		{
			centre = GPlatesMaths::PointOnSphere(polygon_on_sphere->get_interior_centroid());
		}

		void
		visit_polyline_on_sphere(
				GPlatesMaths::PolylineOnSphere::non_null_ptr_to_const_type polyline_on_sphere) override
		{
			centre = GPlatesMaths::PointOnSphere(polyline_on_sphere->get_centroid());
		}
	};


	/**
	 * The issue list: claims the keys the panel handles (so window shortcuts such as A/R of the
	 * topology tools or the plain digit keys don't take them while the list has focus) and takes
	 * focus on the first click.
	 */
	class ProblemsTree :
			public QTreeWidget
	{
	public:

		using QTreeWidget::QTreeWidget;

		//! (key, modifiers, is_shortcut_override) -> handled.
		std::function<bool (int, Qt::KeyboardModifiers, bool)> key_handler;

		//! An item was clicked with the left mouse button.
		std::function<void (QTreeWidgetItem *)> item_clicked;

	protected:

		bool
		event(
				QEvent *event) override
		{
			if (event->type() == QEvent::ShortcutOverride && key_handler)
			{
				QKeyEvent *key_event = static_cast<QKeyEvent *>(event);
				if (key_handler(key_event->key(), key_event->modifiers(), true))
				{
					event->accept();
					return true;
				}
			}
			return QTreeWidget::event(event);
		}

		void
		keyPressEvent(
				QKeyEvent *event) override
		{
			if (key_handler && key_handler(event->key(), event->modifiers(), false))
			{
				event->accept();
				return;
			}
			QTreeWidget::keyPressEvent(event);
		}

		void
		mousePressEvent(
				QMouseEvent *event) override
		{
			// One click both focuses the list and selects (as in the Feature Search panel).
			if (!hasFocus())
			{
				setFocus(Qt::MouseFocusReason);
			}
			QTreeWidget::mousePressEvent(event);

			// Go on the press (as the Feature Search panel does), so it feels immediate.
			if (event->button() == Qt::LeftButton && item_clicked)
			{
				if (QTreeWidgetItem *item = itemAt(event->pos()))
				{
					item_clicked(item);
				}
			}
		}
	};


	bool
	has_no_modifiers(
			Qt::KeyboardModifiers modifiers)
	{
		return (modifiers & ~Qt::KeypadModifier) == Qt::NoModifier;
	}


	QString
	make_entry_key(
			const QString &provider_name,
			const GPlatesAppLogic::ModelIssue &issue)
	{
		const QChar separator(0x1f);
		if (!issue.id.isEmpty())
		{
			return provider_name + separator + QLatin1String("id:") + issue.id;
		}
		return provider_name + separator + issue.category + separator + issue.title + separator +
				(issue.feature_id ? issue.feature_id.get() : QString()) + separator +
				(issue.time ? format_time(issue.time.get()) : QString());
	}


	int
	severity_index(
			GPlatesAppLogic::ModelIssue::Severity severity)
	{
		switch (severity)
		{
		case GPlatesAppLogic::ModelIssue::ERROR:
			return 0;
		case GPlatesAppLogic::ModelIssue::WARNING:
			return 1;
		case GPlatesAppLogic::ModelIssue::INFO:
		default:
			return 2;
		}
	}
}


GPlatesQtWidgets::ProblemsDock::ProblemsDock(
		GPlatesGui::DockState &dock_state,
		ViewportWindow &main_window) :
	DockWidget(tr("Problems"), dock_state, main_window, QString("Problems")),
	d_main_window(main_window),
	d_application_state(main_window.get_application_state()),
	d_view_state(main_window.get_view_state()),
	d_review_list(new GPlatesAppLogic::ReviewListIssueProvider()),
	d_scan_mode(false),
	d_showing(false),
	d_dirty(true),
	d_collecting(false),
	d_last_collect_ms(0),
	d_collect_timer(new QTimer(this)),
	d_filter_timer(new QTimer(this))
{
	for (bool &has_content : d_column_has_content)
	{
		has_content = true;
	}

	// Restore the filter toggles.
	QSettings settings;
	for (const QString &category : settings.value(SETTINGS_HIDDEN_CATEGORIES).toStringList())
	{
		d_hidden_categories.insert(category);
	}
	const QStringList hidden_severities = settings.value(SETTINGS_HIDDEN_SEVERITIES).toStringList();
	d_show_severity[0] = !hidden_severities.contains("error");
	d_show_severity[1] = !hidden_severities.contains("warning");
	d_show_severity[2] = !hidden_severities.contains("info");

	// The selected issue's highlight: a main rendered layer of its own, drawn over everything.
	GPlatesViewOperations::RenderedGeometryCollection &rendered_geometry_collection =
			d_view_state.get_rendered_geometry_collection();
	rendered_geometry_collection.set_main_layer_active(
			GPlatesViewOperations::RenderedGeometryCollection::HIGHLIGHT_LAYER, true);
	// Two child layers, so the colour is drawn over the outline (within one layer, wide lines
	// are drawn after narrow ones).
	d_highlight_outline_layer = rendered_geometry_collection.create_child_rendered_layer_and_transfer_ownership(
			GPlatesViewOperations::RenderedGeometryCollection::HIGHLIGHT_LAYER);
	d_highlight_layer = rendered_geometry_collection.create_child_rendered_layer_and_transfer_ownership(
			GPlatesViewOperations::RenderedGeometryCollection::HIGHLIGHT_LAYER);
	d_highlight_outline_layer->set_active(true);  // rendered layers start inactive
	d_highlight_layer->set_active(true);

	// Window menu actions (their shortcuts work anywhere in the main window).
	d_show_action = new QAction(tr("Show &Problems"), this);
	d_show_action->setObjectName("action_Show_Problems");
	d_show_action->setCheckable(true);
	d_show_action->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M));
	QObject::connect(d_show_action, &QAction::triggered, this, &ProblemsDock::handle_show_action_triggered);

	d_next_action = new QAction(tr("Next Problem"), this);
	d_next_action->setObjectName("action_Next_Problem");
	d_next_action->setShortcut(QKeySequence(Qt::Key_F8));
	QObject::connect(d_next_action, &QAction::triggered, this, &ProblemsDock::go_to_next_issue);

	d_previous_action = new QAction(tr("Previous Problem"), this);
	d_previous_action->setObjectName("action_Previous_Problem");
	d_previous_action->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F8));
	QObject::connect(d_previous_action, &QAction::triggered, this, &ProblemsDock::go_to_previous_issue);

	set_up_ui();

	d_collect_timer->setSingleShot(true);
	d_collect_timer->setInterval(COLLECT_DELAY_MS);
	QObject::connect(d_collect_timer, &QTimer::timeout, this, &ProblemsDock::collect_now);

	d_filter_timer->setSingleShot(true);
	d_filter_timer->setInterval(120);
	QObject::connect(d_filter_timer, &QTimer::timeout, this, &ProblemsDock::rebuild_tree);

	QObject::connect(this, &QDockWidget::visibilityChanged, this, &ProblemsDock::handle_visibility_changed);

	QObject::connect(
			&d_application_state, &GPlatesAppLogic::ApplicationState::reconstructed,
			this, &ProblemsDock::handle_reconstructed);

	GPlatesAppLogic::ModelIssueRegistry &registry = GPlatesAppLogic::ModelIssueRegistry::instance();
	QObject::connect(
			&registry, &GPlatesAppLogic::ModelIssueRegistry::providers_changed,
			this, &ProblemsDock::handle_issues_invalidated);
	QObject::connect(
			&registry, &GPlatesAppLogic::ModelIssueRegistry::issues_invalidated,
			this, &ProblemsDock::handle_issues_invalidated);
	registry.register_provider(d_review_list);

	update_title_and_status();
}


GPlatesQtWidgets::ProblemsDock::~ProblemsDock()
{
}


void
GPlatesQtWidgets::ProblemsDock::set_up_ui()
{
	QWidget *container = new QWidget(this);
	QVBoxLayout *outer = new QVBoxLayout(container);
	outer->setContentsMargins(6, 6, 6, 6);
	outer->setSpacing(4);

	// Filter box and severity toggles.
	{
		QHBoxLayout *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(2);

		d_filter_edit = new QLineEdit(container);
		d_filter_edit->setPlaceholderText(tr("Filter (every word must match)"));
		d_filter_edit->setClearButtonEnabled(true);
		d_filter_edit->setMinimumWidth(60);
		d_filter_edit->installEventFilter(this);
		QObject::connect(d_filter_edit, &QLineEdit::textChanged, d_filter_timer, static_cast<void (QTimer::*)()>(&QTimer::start));
		row->addWidget(d_filter_edit, 1);

		const GPlatesAppLogic::ModelIssue::Severity severities[3] =
		{
			GPlatesAppLogic::ModelIssue::ERROR,
			GPlatesAppLogic::ModelIssue::WARNING,
			GPlatesAppLogic::ModelIssue::INFO
		};
		for (int i = 0; i < 3; ++i)
		{
			QToolButton *button = new QToolButton(container);
			button->setIcon(severity_icon(severities[i]));
			button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
			button->setAutoRaise(true);
			button->setCheckable(true);
			button->setChecked(d_show_severity[i]);
			button->setText("0");
			button->setToolTip(tr("Show %1s").arg(severity_name(severities[i]).toLower()));
			QObject::connect(button, &QToolButton::toggled, this,
					[this, i](bool checked)
					{
						d_show_severity[i] = checked;
						QStringList hidden;
						if (!d_show_severity[0]) hidden << "error";
						if (!d_show_severity[1]) hidden << "warning";
						if (!d_show_severity[2]) hidden << "info";
						QSettings().setValue(SETTINGS_HIDDEN_SEVERITIES, hidden);
						rebuild_tree();
					});
			d_severity_buttons[i] = button;
			row->addWidget(button);
		}
		outer->addLayout(row);
	}

	// Categories, Scan, Review list.
	{
		QHBoxLayout *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(4);

		d_category_menu = new QMenu(container);
		d_category_button = new QToolButton(container);
		d_category_button->setText(tr("Categories"));
		d_category_button->setToolTip(tr("Choose which categories of problems are listed"));
		d_category_button->setPopupMode(QToolButton::InstantPopup);
		d_category_button->setMenu(d_category_menu);
		// Filled when it opens (rebuilding it from a slot of one of its own actions would delete
		// the action while it is still emitting).
		QObject::connect(d_category_menu, &QMenu::aboutToShow, this, &ProblemsDock::update_category_menu);
		row->addWidget(d_category_button);

		d_scan_button = new QToolButton(container);
		d_scan_button->setText(tr("Scan…"));
		QObject::connect(d_scan_button, &QToolButton::clicked, this, &ProblemsDock::choose_scan_time_range);
		row->addWidget(d_scan_button);

		QMenu *review_menu = new QMenu(container);
		QAction *load_review_action = review_menu->addAction(tr("Load Review List…"));
		QObject::connect(load_review_action, &QAction::triggered, this, &ProblemsDock::choose_review_list);
		d_reload_review_action = review_menu->addAction(tr("Reload Review List"));
		QObject::connect(d_reload_review_action, &QAction::triggered, this,
				[this]()
				{
					QString error;
					QStringList warnings;
					if (!load_review_list(d_review_list->get_path(), error, warnings, false))
					{
						QMessageBox::warning(this, tr("Reload Review List"), error);
					}
				});
		d_close_review_action = review_menu->addAction(tr("Close Review List"));
		QObject::connect(d_close_review_action, &QAction::triggered, this,
				[this]()
				{
					d_review_list->close();
					d_pending_comments.clear();
					collect_providers(true/*review_list_only*/);
				});

		d_review_button = new QToolButton(container);
		d_review_button->setText(tr("Review List…"));
		d_review_button->setToolTip(tr("Load a review list (JSON or CSV, e.g. written by an AI agent)"));
		d_review_button->setPopupMode(QToolButton::MenuButtonPopup);
		d_review_button->setMenu(review_menu);
		QObject::connect(d_review_button, &QToolButton::clicked, this, &ProblemsDock::choose_review_list);
		row->addWidget(d_review_button);

		row->addStretch(1);
		outer->addLayout(row);
	}

	// Baseline banner: what is different from the baseline, if comparing with one.
	{
		d_baseline_banner = new QFrame(container);
		d_baseline_banner->setFrameShape(QFrame::StyledPanel);
		QVBoxLayout *banner_layout = new QVBoxLayout(d_baseline_banner);
		banner_layout->setContentsMargins(6, 4, 6, 4);
		banner_layout->setSpacing(3);

		d_baseline_label = new QLabel(d_baseline_banner);
		d_baseline_label->setWordWrap(true);
		banner_layout->addWidget(d_baseline_label);

		d_only_differences_check_box = new QCheckBox(tr("List only the differences"), d_baseline_banner);
		d_only_differences_check_box->setChecked(true);
		QObject::connect(d_only_differences_check_box, &QCheckBox::toggled, this, [this]() { rebuild_tree(); });
		banner_layout->addWidget(d_only_differences_check_box);

		d_baseline_banner->hide();
		outer->addWidget(d_baseline_banner);
	}

	// Scan banner: progress while scanning, then what was scanned.
	{
		d_scan_banner = new QFrame(container);
		d_scan_banner->setFrameShape(QFrame::StyledPanel);
		QVBoxLayout *banner_layout = new QVBoxLayout(d_scan_banner);
		banner_layout->setContentsMargins(6, 4, 6, 4);
		banner_layout->setSpacing(3);

		d_scan_label = new QLabel(d_scan_banner);
		d_scan_label->setWordWrap(true);
		banner_layout->addWidget(d_scan_label);

		QHBoxLayout *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		d_scan_progress = new QProgressBar(d_scan_banner);
		d_scan_progress->setTextVisible(false);
		d_scan_progress->setMaximumHeight(12);
		row->addWidget(d_scan_progress, 1);
		d_scan_cancel_button = new QPushButton(tr("Cancel"), d_scan_banner);
		QObject::connect(d_scan_cancel_button, &QPushButton::clicked, this, &ProblemsDock::cancel_scan);
		row->addWidget(d_scan_cancel_button);
		d_scan_clear_button = new QPushButton(tr("Back to Current Time"), d_scan_banner);
		d_scan_clear_button->setToolTip(tr("Clear the scan results and list the problems at the current time again"));
		QObject::connect(d_scan_clear_button, &QPushButton::clicked, this, &ProblemsDock::clear_scan);
		row->addWidget(d_scan_clear_button);
		banner_layout->addLayout(row);

		d_scan_banner->hide();
		outer->addWidget(d_scan_banner);
	}

	// The list.
	{
		ProblemsTree *tree = new ProblemsTree(container);
		tree->key_handler =
				[this](int key, Qt::KeyboardModifiers modifiers, bool shortcut_override)
				{
					return handle_tree_key(key, modifiers, shortcut_override);
				};
		d_tree = tree;
		d_tree->setColumnCount(NUM_COLUMNS);
		d_tree->setHeaderLabels(QStringList() << tr("Problem") << tr("Category") << tr("Plate") << tr("Ma") << tr("Size"));
		d_tree->headerItem()->setToolTip(COLUMN_TIME, tr("Reconstruction time (Ma)"));
		d_tree->setRootIsDecorated(false);
		d_tree->setUniformRowHeights(true);
		d_tree->setSelectionMode(QAbstractItemView::SingleSelection);
		d_tree->setAllColumnsShowFocus(true);
		d_tree->setAlternatingRowColors(false);
		d_tree->setTextElideMode(Qt::ElideRight);
		d_tree->setMinimumWidth(0);
		d_tree->setMinimumHeight(80);
		d_tree->setSortingEnabled(false);  // sorted by rebuild_tree (keeps time groups in time order)
		QHeaderView *header = d_tree->header();
		header->setStretchLastSection(false);
		header->setSectionResizeMode(COLUMN_PROBLEM, QHeaderView::Stretch);
		for (int column = COLUMN_CATEGORY; column < NUM_COLUMNS; ++column)
		{
			header->setSectionResizeMode(column, QHeaderView::ResizeToContents);
		}
		header->setResizeContentsPrecision(200);
		header->setSectionsClickable(true);
		header->setSortIndicatorShown(true);
		header->setSortIndicator(COLUMN_PROBLEM, Qt::AscendingOrder);
		QObject::connect(header, &QHeaderView::sortIndicatorChanged, this, &ProblemsDock::rebuild_tree);
		QObject::connect(d_tree, &QTreeWidget::currentItemChanged, this, &ProblemsDock::handle_current_item_changed);
		tree->item_clicked = [this](QTreeWidgetItem *item) { handle_item_clicked(item); };
		d_tree->installEventFilter(this);
		outer->addWidget(d_tree, 1);
	}

	// Details of the selected issue, and the review controls.
	{
		d_details_label = new QLabel(container);
		d_details_label->setWordWrap(true);
		d_details_label->setTextFormat(Qt::RichText);
		d_details_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
		d_details_label->setAlignment(Qt::AlignTop | Qt::AlignLeft);
		d_details_label->setContentsMargins(2, 2, 2, 2);
		d_details_area = new QScrollArea(container);
		d_details_area->setWidget(d_details_label);
		d_details_area->setWidgetResizable(true);
		d_details_area->setFrameShape(QFrame::NoFrame);
		d_details_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		d_details_area->setMaximumHeight(110);
		d_details_area->hide();
		outer->addWidget(d_details_area);

		d_review_box = new QFrame(container);
		QVBoxLayout *review_layout = new QVBoxLayout(d_review_box);
		review_layout->setContentsMargins(0, 0, 0, 0);
		review_layout->setSpacing(3);
		d_comment_edit = new QLineEdit(d_review_box);
		d_comment_edit->setPlaceholderText(tr("Comment (optional)"));
		d_comment_edit->setClearButtonEnabled(true);
		QObject::connect(d_comment_edit, &QLineEdit::textEdited, this,
				[this](const QString &text)
				{
					const Entry *entry = current_entry();
					if (entry && entry->is_review)
					{
						d_pending_comments[entry->issue.id] = text;
					}
				});
		QObject::connect(d_comment_edit, &QLineEdit::returnPressed, this, &ProblemsDock::save_comment);
		review_layout->addWidget(d_comment_edit);
		QHBoxLayout *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(4);
		d_accept_button = new QToolButton(d_review_box);
		d_accept_button->setText(tr("Accept"));
		d_accept_button->setIcon(verdict_icon(true));
		d_accept_button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		d_accept_button->setCheckable(true);
		d_accept_button->setToolTip(tr("Accept this item and go to the next one (A in the list; again to clear)"));
		QObject::connect(d_accept_button, &QToolButton::clicked, this, [this]() { set_review_verdict("accept", true); });
		row->addWidget(d_accept_button);
		d_reject_button = new QToolButton(d_review_box);
		d_reject_button->setText(tr("Reject"));
		d_reject_button->setIcon(verdict_icon(false));
		d_reject_button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		d_reject_button->setCheckable(true);
		d_reject_button->setToolTip(tr("Reject this item and go to the next one (R in the list; again to clear)"));
		QObject::connect(d_reject_button, &QToolButton::clicked, this, [this]() { set_review_verdict("reject", true); });
		row->addWidget(d_reject_button);
		row->addStretch(1);
		review_layout->addLayout(row);
		d_review_box->hide();
		outer->addWidget(d_review_box);
	}

	d_status_label = new QLabel(container);
	{
		QFont font = d_status_label->font();
		font.setPointSize(font.pointSize() - 1);
		d_status_label->setFont(font);
		d_status_label->setStyleSheet("color: #888;");
		d_status_label->setWordWrap(true);
	}
	outer->addWidget(d_status_label);

	// In a scroll area, so the dock has (almost) no minimum width (see FeatureSearchDock).
	setWidget(wrap_in_scroll_area(container, this));

	update_scan_controls();
	update_review_controls();
}


QList<QAction *>
GPlatesQtWidgets::ProblemsDock::get_window_menu_actions() const
{
	return QList<QAction *>() << d_show_action << d_next_action << d_previous_action;
}


bool
GPlatesQtWidgets::ProblemsDock::is_showing() const
{
	return !isHidden() && d_showing;
}


void
GPlatesQtWidgets::ProblemsDock::show_panel()
{
	show_and_raise(true);
}


void
GPlatesQtWidgets::ProblemsDock::show_and_raise(
		bool focus_list)
{
	show();
	raise();  // selects its tab in the right-hand column
	d_showing = true;
	d_show_action->setChecked(true);
	if (d_dirty || d_collect_timer->isActive())
	{
		d_collect_timer->stop();
		collect_now();
	}
	if (focus_list)
	{
		d_tree->setFocus(Qt::ShortcutFocusReason);
		if (!d_tree->currentItem())
		{
			const QList<QTreeWidgetItem *> items = get_issue_items();
			if (!items.isEmpty())
			{
				d_tree->setCurrentItem(items.front());
			}
		}
	}
}


void
GPlatesQtWidgets::ProblemsDock::handle_show_action_triggered()
{
	if (is_showing())
	{
		hide();
	}
	else
	{
		show_and_raise(true);
	}
	d_show_action->setChecked(!isHidden());
}


void
GPlatesQtWidgets::ProblemsDock::handle_visibility_changed(
		bool visible)
{
	d_showing = visible;
	d_show_action->setChecked(!isHidden());
	if (visible)
	{
		if (d_dirty)
		{
			schedule_collect();
		}
	}
	else
	{
		// The highlight goes with the panel.
		clear_highlight();
	}
	update_title_and_status();
}


void
GPlatesQtWidgets::ProblemsDock::handle_reconstructed()
{
	render_highlight();  // shown only at the issue's time

	if (d_scan_mode)
	{
		return;  // the scan's results do not depend on the current time
	}
	const bool was_dirty = d_dirty;
	d_dirty = true;
	if (is_showing())
	{
		schedule_collect();
	}
	else if (!was_dirty)
	{
		update_title_and_status();  // the count is stale now
	}
}


void
GPlatesQtWidgets::ProblemsDock::handle_issues_invalidated()
{
	d_dirty = true;
	update_scan_controls();
	if (is_showing() && !d_scan_mode)
	{
		schedule_collect();
	}
}


void
GPlatesQtWidgets::ProblemsDock::schedule_collect()
{
	if (d_last_collect_ms > SLOW_COLLECT_MS)
	{
		d_status_label->setText(tr("Computing…"));
	}
	d_collect_timer->start();  // restarts the pause
}


void
GPlatesQtWidgets::ProblemsDock::collect_now()
{
	if (d_scan_mode)
	{
		collect_providers(true/*review_list_only*/);
		return;
	}
	collect_providers(false);
}


void
GPlatesQtWidgets::ProblemsDock::collect_providers(
		bool review_list_only)
{
	if (d_collecting)
	{
		return;
	}
	d_collecting = true;

	QElapsedTimer timer;
	timer.start();

	const double time = d_application_state.get_current_reconstruction_time();
	QStringList slow_providers;

	const std::vector<std::shared_ptr<GPlatesAppLogic::ModelIssueProvider>> &providers =
			GPlatesAppLogic::ModelIssueRegistry::instance().get_providers();
	std::vector<ProviderIssues> provider_issues;
	for (const std::shared_ptr<GPlatesAppLogic::ModelIssueProvider> &provider : providers)
	{
		// Previous results of this provider.
		std::vector<ProviderIssues>::iterator previous = std::find_if(
				d_provider_issues.begin(), d_provider_issues.end(),
				[&provider](const ProviderIssues &issues) { return issues.provider == provider; });

		const bool is_review = provider == d_review_list;
		if (review_list_only && !is_review)
		{
			if (previous != d_provider_issues.end())
			{
				provider_issues.push_back(*previous);
			}
			continue;
		}

		ProviderIssues issues;
		issues.provider = provider;
		issues.collected_at_time = time;
		QElapsedTimer provider_timer;
		provider_timer.start();
		try
		{
			issues.issues = provider->collect_issues(d_application_state, time);
		}
		catch (const std::exception &exception)
		{
			issues.error = QString::fromUtf8(exception.what());
		}
		catch (...)
		{
			issues.error = tr("unknown error");
		}
		if (provider_timer.elapsed() > SLOW_COLLECT_MS)
		{
			slow_providers << tr("%1 %2 ms").arg(provider->name()).arg(provider_timer.elapsed());
		}
		provider_issues.push_back(issues);
	}
	d_provider_issues.swap(provider_issues);

	if (!review_list_only)
	{
		d_dirty = false;
		d_last_collect_ms = timer.elapsed();
		if (!slow_providers.isEmpty())
		{
			qDebug() << "Problems panel: slow issue providers:" << slow_providers.join(", ");
		}
	}
	d_collecting = false;

	rebuild_entries();
	rebuild_tree();
}


void
GPlatesQtWidgets::ProblemsDock::rebuild_entries()
{
	d_entries.clear();

	if (d_scan_mode)
	{
		d_entries = d_scan.entries;
	}

	for (const ProviderIssues &provider_issues : d_provider_issues)
	{
		const bool is_review = provider_issues.provider == d_review_list;
		if (d_scan_mode && !is_review)
		{
			continue;
		}

		const QString provider_name = provider_issues.provider->name();
		if (!provider_issues.error.isEmpty())
		{
			Entry entry;
			entry.issue.severity = GPlatesAppLogic::ModelIssue::ERROR;
			entry.issue.category = provider_name;
			entry.issue.title = tr("%1 checker failed: %2").arg(provider_name, provider_issues.error);
			entry.provider = provider_issues.provider.get();
			entry.provider_name = provider_name;
			entry.key = make_entry_key(provider_name, entry.issue);
			d_entries.push_back(entry);
		}
		for (const GPlatesAppLogic::ModelIssue &issue : provider_issues.issues)
		{
			Entry entry;
			entry.issue = issue;
			entry.provider = provider_issues.provider.get();
			entry.provider_name = provider_name;
			entry.is_review = is_review;
			if (!is_review)
			{
				entry.collected_at_time = provider_issues.collected_at_time;
			}
			entry.key = make_entry_key(provider_name, issue);
			d_entries.push_back(entry);
		}
	}
}


bool
GPlatesQtWidgets::ProblemsDock::entry_passes_filter(
		const Entry &entry,
		const QStringList &tokens) const
{
	if (d_hidden_categories.contains(entry.issue.category))
	{
		return false;
	}
	if (!d_baseline_banner->isHidden() &&
		d_only_differences_check_box->isChecked() &&
		entry.provider_name != BASELINE_PROVIDER_NAME)
	{
		return false;
	}
	if (tokens.isEmpty())
	{
		return true;
	}

	const GPlatesAppLogic::ModelIssue &issue = entry.issue;
	QStringList parts;
	parts << severity_name(issue.severity) << issue.category << issue.title << issue.detail
			<< entry.provider_name << issue.id;
	if (issue.plate_id)
	{
		parts << QString::number(issue.plate_id.get());
	}
	if (issue.time)
	{
		parts << format_time(issue.time.get());
	}
	if (issue.feature_id)
	{
		parts << issue.feature_id.get();
	}
	if (entry.is_review)
	{
		const boost::optional<GPlatesAppLogic::ReviewListIssueProvider::Verdict> verdict =
				d_review_list->get_verdict(issue.id);
		parts << (verdict ? verdict->verdict + "ed " + verdict->comment : QString("unreviewed"));
	}
	const QString haystack = parts.join(QLatin1Char(' ')).toLower();
	for (const QString &token : tokens)
	{
		if (!haystack.contains(token))
		{
			return false;
		}
	}
	return true;
}


void
GPlatesQtWidgets::ProblemsDock::set_comparing_with_baseline(
		bool comparing)
{
	d_baseline_banner->setVisible(comparing);
	d_baseline_label->setText(tr("Comparing with the baseline..."));
	d_only_differences_check_box->setChecked(true);
	rebuild_tree();
}


void
GPlatesQtWidgets::ProblemsDock::rebuild_tree()
{
	d_filter_timer->stop();

	// The comparison's summary: of the current time, or how many of the scanned times differ.
	if (!d_baseline_banner->isHidden())
	{
		int num_summaries = 0;
		QString title, detail;
		for (const Entry &entry : d_entries)
		{
			if (entry.provider_name == BASELINE_PROVIDER_NAME && entry.issue.category == BASELINE_PROVIDER_NAME &&
				num_summaries++ == 0)
			{
				title = entry.issue.title;
				detail = entry.issue.detail;
			}
		}
		if (d_scan_mode)
		{
			d_baseline_label->setText(num_summaries == 0
					? tr("No difference from the baseline at the scanned times")
					: tr("%1: different at %2 of the scanned times").arg(title.section(':', 0, 0)).arg(num_summaries));
			d_baseline_label->setToolTip(QString());
		}
		else if (num_summaries > 0)
		{
			d_baseline_label->setText(title);
			d_baseline_label->setToolTip(detail);
		}
	}

	// Keep the selection (an issue by its key, or a time group).
	QString selected_key = d_selected_key;  // also when the filter hid the selected issue
	boost::optional<double> selected_group_time;
	if (QTreeWidgetItem *current_item = d_tree->currentItem())
	{
		if (const Entry *entry = get_entry(current_item))
		{
			selected_key = entry->key;
		}
		else if (current_item->data(0, GROUP_TIME_ROLE).isValid())
		{
			selected_group_time = current_item->data(0, GROUP_TIME_ROLE).toDouble();
		}
	}

	const QStringList tokens = d_filter_edit->text().toLower().split(
			QLatin1Char(' '),
#if QT_VERSION >= QT_VERSION_CHECK(5,15,0)
			Qt::SkipEmptyParts
#else
			QString::SkipEmptyParts
#endif
			);

	// Filter (the severity counts are of the issues that pass the other filters).
	int severity_counts[3] = { 0, 0, 0 };
	std::vector<int> shown;
	for (int index = 0; index < static_cast<int>(d_entries.size()); ++index)
	{
		const Entry &entry = d_entries[index];
		if (!entry_passes_filter(entry, tokens))
		{
			continue;
		}
		const int severity = severity_index(entry.issue.severity);
		++severity_counts[severity];
		if (d_show_severity[severity])
		{
			shown.push_back(index);
		}
	}
	for (int i = 0; i < 3; ++i)
	{
		d_severity_buttons[i]->setText(QString::number(severity_counts[i]));
	}
	d_category_button->setText(d_hidden_categories.isEmpty()
			? tr("Categories")
			: tr("Categories (%1 hidden)").arg(d_hidden_categories.size()));

	// Sort (stable, so ties keep the providers' own order - eg, a review list's order).
	const int sort_column = d_tree->header()->sortIndicatorSection();
	const bool descending = d_tree->header()->sortIndicatorOrder() == Qt::DescendingOrder;
	// Missing values (no plate, time or size) last, whatever the direction; ties: errors first,
	// then the providers' own order.
	auto compare_optional =
			[](const auto &a, const auto &b, bool &missing_a, bool &missing_b) -> int
			{
				missing_a = !a;
				missing_b = !b;
				if (!a || !b) return 0;
				return a.get() < b.get() ? -1 : (b.get() < a.get() ? 1 : 0);
			};
	std::stable_sort(shown.begin(), shown.end(),
			[&](int a_index, int b_index)
			{
				const GPlatesAppLogic::ModelIssue &a = d_entries[a_index].issue;
				const GPlatesAppLogic::ModelIssue &b = d_entries[b_index].issue;
				const int severity_order = severity_index(a.severity) - severity_index(b.severity);
				bool missing_a = false, missing_b = false;
				int order = 0;
				switch (sort_column)
				{
				case COLUMN_CATEGORY:
					order = QString::localeAwareCompare(a.category, b.category);
					break;
				case COLUMN_PLATE:
					order = compare_optional(a.plate_id, b.plate_id, missing_a, missing_b);
					break;
				case COLUMN_TIME:
					order = compare_optional(a.time, b.time, missing_a, missing_b);
					break;
				case COLUMN_SIZE:
					order = compare_optional(a.magnitude, b.magnitude, missing_a, missing_b);
					break;
				case COLUMN_PROBLEM:
				default:
					order = severity_order;
					break;
				}
				if (missing_a != missing_b)
				{
					return missing_b;
				}
				if (order != 0)
				{
					return descending ? order > 0 : order < 0;
				}
				return severity_order < 0;
			});

	// Which columns have anything to show.
	for (bool &has_content : d_column_has_content)
	{
		has_content = false;
	}
	d_column_has_content[COLUMN_PROBLEM] = true;
	for (int index : shown)
	{
		const GPlatesAppLogic::ModelIssue &issue = d_entries[index].issue;
		d_column_has_content[COLUMN_CATEGORY] = true;
		d_column_has_content[COLUMN_PLATE] = d_column_has_content[COLUMN_PLATE] || issue.plate_id;
		d_column_has_content[COLUMN_TIME] = d_column_has_content[COLUMN_TIME] || issue.time;
		d_column_has_content[COLUMN_SIZE] = d_column_has_content[COLUMN_SIZE] || issue.magnitude;
	}
	if (d_scan_mode)
	{
		d_column_has_content[COLUMN_TIME] = false;  // the time groups show it
	}

	const QBrush reviewed_brush(d_tree->palette().color(QPalette::Disabled, QPalette::Text));

	auto make_item =
			[&](int index) -> QTreeWidgetItem *
			{
				const Entry &entry = d_entries[index];
				const GPlatesAppLogic::ModelIssue &issue = entry.issue;
				QTreeWidgetItem *item = new QTreeWidgetItem();
				item->setData(0, ENTRY_INDEX_ROLE, index);
				item->setText(COLUMN_PROBLEM, issue.title);
				item->setText(COLUMN_CATEGORY, issue.category);
				if (issue.plate_id)
				{
					item->setText(COLUMN_PLATE, QString::number(issue.plate_id.get()));
				}
				if (issue.time)
				{
					item->setText(COLUMN_TIME, format_time(issue.time.get()));
				}
				if (issue.magnitude)
				{
					item->setText(COLUMN_SIZE, format_magnitude(issue.magnitude.get(), issue.magnitude_unit));
				}
				for (int column = COLUMN_PLATE; column < NUM_COLUMNS; ++column)
				{
					item->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
				}

				QString tooltip = QString("<b>%1</b>").arg(issue.title.toHtmlEscaped());
				if (!issue.detail.isEmpty())
				{
					tooltip += "<br>" + issue.detail.toHtmlEscaped().replace("\n", "<br>");
				}
				tooltip += QString("<br><i>%1 · %2</i>").arg(severity_name(issue.severity), entry.provider_name.toHtmlEscaped());

				boost::optional<GPlatesAppLogic::ReviewListIssueProvider::Verdict> verdict;
				if (entry.is_review)
				{
					verdict = d_review_list->get_verdict(issue.id);
				}
				if (verdict)
				{
					const bool accepted = verdict->verdict == "accept";
					item->setIcon(COLUMN_PROBLEM, verdict_icon(accepted));
					for (int column = 0; column < NUM_COLUMNS; ++column)
					{
						item->setForeground(column, reviewed_brush);
					}
					tooltip += QString("<br>%1%2").arg(accepted ? tr("Accepted") : tr("Rejected"),
							verdict->comment.isEmpty() ? QString() : ": " + verdict->comment.toHtmlEscaped());
				}
				else
				{
					item->setIcon(COLUMN_PROBLEM, severity_icon(issue.severity));
				}
				item->setToolTip(COLUMN_PROBLEM, tooltip);
				return item;
			};

	QSignalBlocker blocker(d_tree);
	d_tree->setUpdatesEnabled(false);
	d_tree->clear();

	QTreeWidgetItem *item_to_select = nullptr;
	int num_rows = 0;
	if (d_scan_mode)
	{
		// Group by time, young to old (issues without a time last).
		std::map<double, std::vector<int>> groups;
		std::vector<int> no_time;
		for (int index : shown)
		{
			const boost::optional<double> &time = d_entries[index].issue.time;
			if (time)
			{
				groups[std::round(time.get() / TIME_EPSILON) * TIME_EPSILON].push_back(index);
			}
			else
			{
				no_time.push_back(index);
			}
		}

		auto add_group =
				[&](const QString &label, const boost::optional<double> &time, const std::vector<int> &indices)
				{
					QTreeWidgetItem *group_item = new QTreeWidgetItem(d_tree);
					group_item->setData(0, ENTRY_INDEX_ROLE, -1);
					if (time)
					{
						group_item->setData(0, GROUP_TIME_ROLE, time.get());
					}
					group_item->setText(0, tr("%1  (%2)").arg(label).arg(indices.size()));
					QFont font = group_item->font(0);
					font.setBold(true);
					group_item->setFont(0, font);
					group_item->setFirstColumnSpanned(true);
					group_item->setToolTip(0, time
							? tr("Click or press Return to go to %1 Ma").arg(format_time(time.get()))
							: QString());
					if (time && selected_group_time && std::fabs(time.get() - selected_group_time.get()) < TIME_EPSILON)
					{
						item_to_select = group_item;
					}
					for (int index : indices)
					{
						if (num_rows >= MAX_ROWS)
						{
							break;
						}
						QTreeWidgetItem *item = make_item(index);
						group_item->addChild(item);
						++num_rows;
						if (!selected_key.isEmpty() && d_entries[index].key == selected_key)
						{
							item_to_select = item;
						}
					}
					group_item->setExpanded(true);
				};
		for (const auto &group : groups)
		{
			add_group(tr("%1 Ma").arg(format_time(group.first)), group.first, group.second);
		}
		if (!no_time.empty())
		{
			add_group(tr("No time"), boost::none, no_time);
		}
		d_tree->setRootIsDecorated(true);
	}
	else
	{
		QList<QTreeWidgetItem *> items;
		for (int index : shown)
		{
			if (num_rows >= MAX_ROWS)
			{
				break;
			}
			QTreeWidgetItem *item = make_item(index);
			items.push_back(item);
			++num_rows;
			if (!selected_key.isEmpty() && d_entries[index].key == selected_key)
			{
				item_to_select = item;
			}
		}
		d_tree->addTopLevelItems(items);
		d_tree->setRootIsDecorated(false);
	}

	update_column_visibility();
	d_tree->setUpdatesEnabled(true);

	if (item_to_select)
	{
		d_tree->setCurrentItem(item_to_select);
		d_tree->scrollToItem(item_to_select);
	}

	blocker.unblock();
	handle_current_item_changed();
	update_title_and_status();
}


void
GPlatesQtWidgets::ProblemsDock::update_column_visibility()
{
	// Columns with nothing in them are hidden, and so are the less important ones when the panel
	// is narrow, so the problem's title keeps at least about half the width (the tooltip and the
	// details below the list show everything).
	const int width = d_tree->viewport()->width();
	const int min_title_width = std::max(150, width / 2);
	int used_width = 0;
	const Column columns_by_importance[] = { COLUMN_TIME, COLUMN_PLATE, COLUMN_SIZE, COLUMN_CATEGORY };
	for (Column column : columns_by_importance)
	{
		bool show = d_column_has_content[column];
		if (show)
		{
			const int column_width = std::max(
					d_tree->header()->sectionSizeHint(column),
					static_cast<QAbstractItemView *>(d_tree)->sizeHintForColumn(column));  // public there
			show = width - used_width - column_width >= min_title_width;
			if (show)
			{
				used_width += column_width;
			}
		}
		d_tree->setColumnHidden(column, !show);
	}
}


void
GPlatesQtWidgets::ProblemsDock::update_title_and_status()
{
	// Open problems: everything listed but review items that have a verdict.
	int num_open = 0;
	for (const Entry &entry : d_entries)
	{
		if (!entry.is_review || !d_review_list->get_verdict(entry.issue.id))
		{
			++num_open;
		}
	}

	// The count is not shown while it is out of date and the panel is hidden (while showing, the
	// old count stays until the issues are re-collected, so the tab does not flicker).
	const bool stale = d_dirty && !d_scan_mode && !is_showing();
	setWindowTitle(num_open > 0 && !stale ? tr("Problems (%1)").arg(num_open) : tr("Problems"));

	int num_listed = 0;
	for (int i = 0; i < d_tree->topLevelItemCount(); ++i)
	{
		QTreeWidgetItem *item = d_tree->topLevelItem(i);
		num_listed += (item->data(0, ENTRY_INDEX_ROLE).toInt() < 0) ? item->childCount() : 1;
	}

	QStringList status;
	if (d_scan_mode)
	{
		status << tr("%1 listed").arg(num_listed);
	}
	else
	{
		// The time the issues were collected at.
		double collected_at_time = d_application_state.get_current_reconstruction_time();
		for (const ProviderIssues &provider_issues : d_provider_issues)
		{
			if (provider_issues.provider != d_review_list)
			{
				collected_at_time = provider_issues.collected_at_time;
				break;
			}
		}
		status << tr("%n problem(s) at %1 Ma", "", static_cast<int>(d_entries.size()))
				.arg(format_time(collected_at_time));
	}
	const int num_hidden = static_cast<int>(d_entries.size()) - num_listed;
	if (num_hidden > 0)
	{
		status << tr("%1 hidden by filters").arg(num_hidden);
	}
	if (num_listed >= MAX_ROWS)
	{
		status << tr("only the first %1 listed").arg(MAX_ROWS);
	}
	if (d_review_list->is_loaded())
	{
		status << tr("Review: %1 (%2 of %3 done)")
				.arg(d_review_list->get_title())
				.arg(d_review_list->get_num_reviewed())
				.arg(d_review_list->get_items().size());
	}
	if (GPlatesAppLogic::ModelIssueRegistry::instance().get_providers().size() <= 1 &&
		!d_review_list->is_loaded())
	{
		status << tr("No model checks are installed yet - load a review list to review places and times.");
	}
	d_status_label->setText(status.join(QString::fromUtf8(" · ")));
}


void
GPlatesQtWidgets::ProblemsDock::update_category_menu()
{
	QStringList categories;
	for (const Entry &entry : d_entries)
	{
		if (!categories.contains(entry.issue.category))
		{
			categories << entry.issue.category;
		}
	}
	// Hidden categories stay in the menu so they can be shown again.
	for (const QString &category : d_hidden_categories)
	{
		if (!categories.contains(category))
		{
			categories << category;
		}
	}
	categories.sort(Qt::CaseInsensitive);

	d_category_menu->clear();
	QAction *show_all_action = d_category_menu->addAction(tr("Show All"));
	show_all_action->setEnabled(!d_hidden_categories.isEmpty());
	QObject::connect(show_all_action, &QAction::triggered, this,
			[this]()
			{
				d_hidden_categories.clear();
				QSettings().setValue(SETTINGS_HIDDEN_CATEGORIES, QStringList());
				rebuild_tree();
			});
	d_category_menu->addSeparator();
	for (const QString &category : categories)
	{
		QAction *action = d_category_menu->addAction(category.isEmpty() ? tr("(none)") : category);
		action->setCheckable(true);
		action->setChecked(!d_hidden_categories.contains(category));
		QObject::connect(action, &QAction::toggled, this,
				[this, category](bool checked)
				{
					if (checked)
					{
						d_hidden_categories.remove(category);
					}
					else
					{
						d_hidden_categories.insert(category);
					}
					QSettings().setValue(SETTINGS_HIDDEN_CATEGORIES, QStringList(d_hidden_categories.values()));
					rebuild_tree();
				});
	}
}


const GPlatesQtWidgets::ProblemsDock::Entry *
GPlatesQtWidgets::ProblemsDock::get_entry(
		QTreeWidgetItem *item) const
{
	if (!item)
	{
		return nullptr;
	}
	bool ok = false;
	const int index = item->data(0, ENTRY_INDEX_ROLE).toInt(&ok);
	if (!ok || index < 0 || index >= static_cast<int>(d_entries.size()))
	{
		return nullptr;
	}
	return &d_entries[index];
}


const GPlatesQtWidgets::ProblemsDock::Entry *
GPlatesQtWidgets::ProblemsDock::current_entry() const
{
	return get_entry(d_tree->currentItem());
}


QList<QTreeWidgetItem *>
GPlatesQtWidgets::ProblemsDock::get_issue_items() const
{
	QList<QTreeWidgetItem *> items;
	for (int i = 0; i < d_tree->topLevelItemCount(); ++i)
	{
		QTreeWidgetItem *item = d_tree->topLevelItem(i);
		if (item->data(0, ENTRY_INDEX_ROLE).toInt() < 0)
		{
			for (int c = 0; c < item->childCount(); ++c)
			{
				items.push_back(item->child(c));
			}
		}
		else
		{
			items.push_back(item);
		}
	}
	return items;
}


void
GPlatesQtWidgets::ProblemsDock::handle_current_item_changed()
{
	QTreeWidgetItem *item = d_tree->currentItem();
	const Entry *entry = get_entry(item);
	if (!entry)
	{
		if (item && item->data(0, GROUP_TIME_ROLE).isValid())
		{
			d_details_label->setText(tr("<b>%1 Ma</b> - %n problem(s). Click or press Return to go to this time.",
					"", item->childCount())
					.arg(format_time(item->data(0, GROUP_TIME_ROLE).toDouble())));
			d_details_area->show();
		}
		else
		{
			d_details_area->hide();
		}
		update_review_controls();
		return;
	}

	d_selected_key = entry->key;

	const GPlatesAppLogic::ModelIssue &issue = entry->issue;
	QString text = QString("<b>%1</b>").arg(issue.title.toHtmlEscaped());
	if (!issue.detail.isEmpty())
	{
		text += "<br>" + issue.detail.toHtmlEscaped().replace("\n", "<br>");
	}
	QStringList facts;
	facts << severity_name(issue.severity) << issue.category.toHtmlEscaped();
	if (issue.plate_id)
	{
		facts << tr("plate %1").arg(issue.plate_id.get());
	}
	if (issue.time)
	{
		facts << tr("%1 Ma").arg(format_time(issue.time.get()));
	}
	if (issue.magnitude)
	{
		facts << format_magnitude(issue.magnitude.get(), issue.magnitude_unit).toHtmlEscaped();
	}
	if (issue.lat && issue.lon)
	{
		facts << format_lat_lon(issue.lat.get(), issue.lon.get());
	}
	if (issue.feature_id)
	{
		facts << issue.feature_id->toHtmlEscaped();
	}
	if (entry->is_review && !issue.id.isEmpty())
	{
		facts << tr("id %1").arg(issue.id.toHtmlEscaped());
	}
	text += QString("<br><span style=\"color:gray\">%1</span>").arg(facts.join(QString::fromUtf8(" · ")));
	d_details_label->setText(text);
	d_details_area->show();

	update_review_controls();
}


void
GPlatesQtWidgets::ProblemsDock::update_review_controls()
{
	const Entry *entry = current_entry();
	if (!entry || !entry->is_review)
	{
		d_review_box->hide();
		return;
	}

	const boost::optional<GPlatesAppLogic::ReviewListIssueProvider::Verdict> verdict =
			d_review_list->get_verdict(entry->issue.id);
	const QString comment = d_pending_comments.contains(entry->issue.id)
			? d_pending_comments.value(entry->issue.id)
			: (verdict ? verdict->comment : QString());
	if (d_comment_edit->text() != comment)
	{
		d_comment_edit->setText(comment);
	}
	d_accept_button->setChecked(verdict && verdict->verdict == "accept");
	d_reject_button->setChecked(verdict && verdict->verdict == "reject");
	d_review_box->show();
}


void
GPlatesQtWidgets::ProblemsDock::update_scan_controls()
{
	const bool can_scan = !get_scan_providers().empty();
	d_scan_button->setEnabled(can_scan && !d_scan.running);
	d_scan_button->setToolTip(can_scan
			? tr("Scan a range of times for problems (by the checks that can)")
			: tr("None of the installed checks can scan a range of times"));

	d_reload_review_action->setEnabled(d_review_list->is_loaded());
	d_close_review_action->setEnabled(d_review_list->is_loaded());

	if (!d_scan_mode)
	{
		d_scan_banner->hide();
		return;
	}

	d_scan_progress->setVisible(d_scan.running);
	d_scan_cancel_button->setVisible(d_scan.running);
	d_scan_clear_button->setVisible(!d_scan.running);

	const QString range = tr("%1–%2 Ma every %3 Myr")
			.arg(format_time(d_scan.begin_time), format_time(d_scan.end_time), format_time(d_scan.time_step));
	if (d_scan.running)
	{
		const std::size_t num_times = d_scan.times.size();
		d_scan_progress->setMaximum(static_cast<int>(num_times));
		d_scan_progress->setValue(static_cast<int>(d_scan.next_index));
		const double next_time = d_scan.next_index < num_times ? d_scan.times[d_scan.next_index] : d_scan.end_time;
		d_scan_label->setText(tr("Scanning %1: %2 Ma… (%n problem(s) so far)", "", static_cast<int>(d_scan.entries.size()))
				.arg(range, format_time(next_time)));
	}
	else
	{
		QString text = tr("Scanned %1: %n problem(s)", "", static_cast<int>(d_scan.entries.size())).arg(range);
		if (d_scan.cancelled)
		{
			const double last_time = d_scan.next_index > 0 ? d_scan.times[d_scan.next_index - 1] : d_scan.begin_time;
			text += tr(" (cancelled after %1 Ma)").arg(format_time(last_time));
		}
		if (!d_scan.errors.isEmpty())
		{
			text += "<br>" + tr("Errors: %1").arg(d_scan.errors.mid(0, 3).join("; ").toHtmlEscaped());
		}
		d_scan_label->setText(text);
	}
	d_scan_banner->show();
}


void
GPlatesQtWidgets::ProblemsDock::handle_item_clicked(
		QTreeWidgetItem *item)
{
	go_to_item(item);
}


bool
GPlatesQtWidgets::ProblemsDock::handle_tree_key(
		int key,
		Qt::KeyboardModifiers modifiers,
		bool shortcut_override)
{
	if (!has_no_modifiers(modifiers))
	{
		return false;
	}

	if (key == Qt::Key_Return || key == Qt::Key_Enter)
	{
		if (!shortcut_override)
		{
			go_to_item(d_tree->currentItem());
		}
		return true;
	}

	if (key == Qt::Key_A || key == Qt::Key_R)
	{
		const Entry *entry = current_entry();
		if (!entry || !entry->is_review)
		{
			return false;
		}
		if (!shortcut_override)
		{
			set_review_verdict(key == Qt::Key_A ? "accept" : "reject", true/*advance*/);
		}
		return true;
	}

	return false;
}


void
GPlatesQtWidgets::ProblemsDock::go_to_item(
		QTreeWidgetItem *item)
{
	if (!item)
	{
		return;
	}
	if (const Entry *entry = get_entry(item))
	{
		// Copy: going there reconstructs, which may re-collect the issues.
		const Entry entry_copy = *entry;
		go_to_entry(entry_copy);
		return;
	}
	if (item->data(0, GROUP_TIME_ROLE).isValid())
	{
		QJsonObject command, result;
		command["time"] = item->data(0, GROUP_TIME_ROLE).toDouble();
		GPlatesGui::AgentViewCommands::execute("set_time", command, result, d_main_window);
	}
}


void
GPlatesQtWidgets::ProblemsDock::go_to_entry(
		const Entry &entry)
{
	const GPlatesAppLogic::ModelIssue &issue = entry.issue;
	QStringList notes;

	// The time first (the feature and geometry are looked up at that time).
	if (issue.time &&
		std::fabs(issue.time.get() - d_application_state.get_current_reconstruction_time()) > TIME_EPSILON)
	{
		QJsonObject command, result;
		command["time"] = issue.time.get();
		GPlatesGui::AgentViewCommands::execute("set_time", command, result, d_main_window);
		if (!result.value("ok").toBool())
		{
			notes << result.value("error").toString();
		}
	}

	// The geometry, reconstructed to the current time if it is a present-day one.
	Highlight highlight;
	if (issue.geometry)
	{
		GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type geometry = issue.geometry.get();
		if (!issue.geometry_is_reconstructed && issue.plate_id)
		{
			const GPlatesMaths::FiniteRotation rotation =
					d_application_state.get_current_reconstruction()
							.get_default_reconstruction_layer_output()->get_reconstruction_tree()
									->get_composed_absolute_rotation(issue.plate_id.get());
			geometry = rotation * geometry;
		}
		highlight.geometry = geometry;
	}
	if (issue.lat && issue.lon && !issue.geometry)
	{
		highlight.point = GPlatesMaths::LatLonPoint(issue.lat.get(), issue.lon.get());
	}
	highlight.time = issue.time ? issue.time : entry.collected_at_time;

	// Focus the feature (this also centres on it)...
	if (issue.feature_id)
	{
		QJsonObject command, result;
		command["feature_id"] = issue.feature_id.get();
		GPlatesGui::AgentViewCommands::execute("focus", command, result, d_main_window);
		if (!result.value("ok").toBool())
		{
			notes << result.value("error").toString();
		}
	}

	// ...then centre on the issue's own position (or its geometry, or its plate).
	boost::optional<GPlatesMaths::LatLonPoint> centre;
	if (issue.lat && issue.lon)
	{
		centre = GPlatesMaths::LatLonPoint(issue.lat.get(), issue.lon.get());
	}
	else if (highlight.geometry)
	{
		GeometryCentre geometry_centre;
		highlight.geometry.get()->accept_visitor(geometry_centre);
		if (geometry_centre.centre)
		{
			centre = GPlatesMaths::make_lat_lon_point(geometry_centre.centre.get());
		}
	}
	if (centre)
	{
		QJsonObject command, result;
		command["lat"] = centre->latitude();
		command["lon"] = centre->longitude();
		GPlatesGui::AgentViewCommands::execute("focus", command, result, d_main_window);
	}
	else if (!issue.feature_id && issue.plate_id)
	{
		QJsonObject command, result;
		command["plate_id"] = static_cast<double>(issue.plate_id.get());
		GPlatesGui::AgentViewCommands::execute("focus", command, result, d_main_window);
		if (!result.value("ok").toBool())
		{
			notes << result.value("error").toString();
		}
	}

	set_highlight(highlight);

	if (!notes.isEmpty())
	{
		d_main_window.statusBar()->showMessage(notes.join(" "), 8000);
	}
}


void
GPlatesQtWidgets::ProblemsDock::go_to_next_issue()
{
	step_issue(+1);
}


void
GPlatesQtWidgets::ProblemsDock::go_to_previous_issue()
{
	step_issue(-1);
}


void
GPlatesQtWidgets::ProblemsDock::step_issue(
		int direction)
{
	if (!is_showing())
	{
		show_and_raise(false/*focus_list*/);  // leave the keyboard focus where it is
	}
	else if (d_collect_timer->isActive())
	{
		d_collect_timer->stop();
		collect_now();
	}

	const QList<QTreeWidgetItem *> items = get_issue_items();
	if (items.isEmpty())
	{
		d_main_window.statusBar()->showMessage(tr("No problems listed."), 3000);
		return;
	}

	const int current_index = items.indexOf(d_tree->currentItem());
	const int count = items.size();
	int index;
	if (current_index < 0)
	{
		index = direction > 0 ? 0 : count - 1;
	}
	else
	{
		index = ((current_index + direction) % count + count) % count;
	}

	QTreeWidgetItem *item = items[index];
	d_tree->setCurrentItem(item);
	d_tree->scrollToItem(item);
	go_to_item(item);
}


void
GPlatesQtWidgets::ProblemsDock::set_highlight(
		const Highlight &highlight)
{
	d_highlight = highlight;
	render_highlight();
}


void
GPlatesQtWidgets::ProblemsDock::clear_highlight()
{
	d_highlight = Highlight();
	render_highlight();
}


void
GPlatesQtWidgets::ProblemsDock::render_highlight()
{
	if (!d_highlight_layer)
	{
		return;
	}

	const bool at_time = !d_highlight.time ||
			std::fabs(d_highlight.time.get() - d_application_state.get_current_reconstruction_time()) < TIME_EPSILON;
	const bool has_highlight = d_highlight.geometry || d_highlight.point;
	if (d_highlight_layer->is_empty() && !(has_highlight && at_time))
	{
		return;  // nothing drawn and nothing to draw
	}

	GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;
	d_highlight_outline_layer->clear_rendered_geometries();
	d_highlight_layer->clear_rendered_geometries();
	if (!has_highlight || !at_time)
	{
		return;
	}

	// A bright yellow line on a black one, visible over any plate colour.
	const GPlatesGui::Colour outline(0, 0, 0, 0.85f);
	const GPlatesGui::Colour colour(1.0f, 0.86f, 0.0f, 1.0f);
	if (d_highlight.geometry)
	{
		d_highlight_outline_layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_geometry_on_sphere(
						d_highlight.geometry.get(), outline, 13.0f, 6.5f));
		d_highlight_layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_geometry_on_sphere(
						d_highlight.geometry.get(), colour, 9.0f, 3.0f));
	}
	if (d_highlight.point)
	{
		const GPlatesMaths::PointOnSphere point = GPlatesMaths::make_point_on_sphere(d_highlight.point.get());
		d_highlight_outline_layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(point, outline, 16.0f));
		d_highlight_layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(point, colour, 11.0f));
	}
}


void
GPlatesQtWidgets::ProblemsDock::set_review_verdict(
		const QString &verdict,
		bool advance)
{
	const Entry *entry = current_entry();
	if (!entry || !entry->is_review)
	{
		return;
	}
	const QString id = entry->issue.id;

	// The same verdict again clears it.
	const boost::optional<GPlatesAppLogic::ReviewListIssueProvider::Verdict> existing =
			d_review_list->get_verdict(id);
	const QString new_verdict = (existing && existing->verdict == verdict) ? QString() : verdict;

	QString error;
	if (!d_review_list->set_verdict(id, new_verdict, d_comment_edit->text().trimmed(), error))
	{
		QMessageBox::warning(this, tr("Review List"), error);
		update_review_controls();
		return;
	}
	d_pending_comments.remove(id);
	rebuild_tree();  // icons, counts (the selection is kept)

	if (!advance || new_verdict.isEmpty())
	{
		return;
	}

	// On to the next item without a verdict (in list order, wrapping round).
	const QList<QTreeWidgetItem *> items = get_issue_items();
	const int current_index = items.indexOf(d_tree->currentItem());
	for (int step = 1; step <= items.size(); ++step)
	{
		QTreeWidgetItem *item = items[(current_index + step + items.size()) % items.size()];
		const Entry *candidate = get_entry(item);
		if (candidate && candidate->is_review && !d_review_list->get_verdict(candidate->issue.id))
		{
			d_tree->setCurrentItem(item);
			d_tree->scrollToItem(item);
			go_to_item(item);
			return;
		}
	}
	d_main_window.statusBar()->showMessage(
			tr("Every item of \"%1\" has a verdict (%2).")
					.arg(d_review_list->get_title(), QDir::toNativeSeparators(d_review_list->get_verdicts_path())),
			8000);
}


void
GPlatesQtWidgets::ProblemsDock::save_comment()
{
	const Entry *entry = current_entry();
	if (!entry || !entry->is_review)
	{
		return;
	}
	const boost::optional<GPlatesAppLogic::ReviewListIssueProvider::Verdict> verdict =
			d_review_list->get_verdict(entry->issue.id);
	if (!verdict)
	{
		d_main_window.statusBar()->showMessage(
				tr("The comment is saved with the verdict - press Accept or Reject."), 5000);
		return;
	}
	QString error;
	if (!d_review_list->set_verdict(entry->issue.id, verdict->verdict, d_comment_edit->text().trimmed(), error))
	{
		QMessageBox::warning(this, tr("Review List"), error);
		return;
	}
	d_pending_comments.remove(entry->issue.id);
	d_main_window.statusBar()->showMessage(tr("Comment saved."), 3000);
	rebuild_tree();
	d_tree->setFocus(Qt::OtherFocusReason);
}


bool
GPlatesQtWidgets::ProblemsDock::load_review_list(
		const QString &path,
		QString &error,
		QStringList &warnings,
		bool show_panel)
{
	if (!d_review_list->load(path, error, warnings))
	{
		return false;
	}
	d_pending_comments.clear();
	collect_providers(true/*review_list_only*/);
	update_scan_controls();

	if (show_panel)
	{
		show_and_raise(false/*focus_list*/);
	}

	// Select the first item without a verdict (without going there).
	for (QTreeWidgetItem *item : get_issue_items())
	{
		const Entry *entry = get_entry(item);
		if (entry && entry->is_review && !d_review_list->get_verdict(entry->issue.id))
		{
			d_tree->setCurrentItem(item);
			d_tree->scrollToItem(item);
			break;
		}
	}

	d_main_window.statusBar()->showMessage(
			tr("Loaded review list \"%1\" (%2 items).").arg(d_review_list->get_title()).arg(d_review_list->get_items().size()),
			5000);
	return true;
}


void
GPlatesQtWidgets::ProblemsDock::choose_review_list()
{
	QSettings settings;
	const QString directory = d_review_list->is_loaded()
			? QFileInfo(d_review_list->get_path()).absolutePath()
			: settings.value(SETTINGS_REVIEW_LIST_DIR).toString();
	const QString path = QFileDialog::getOpenFileName(
			this,
			tr("Load Review List"),
			directory,
			tr("Review lists (*.json *.csv);;All files (*)"));
	if (path.isEmpty())
	{
		return;
	}
	settings.setValue(SETTINGS_REVIEW_LIST_DIR, QFileInfo(path).absolutePath());

	QString error;
	QStringList warnings;
	if (!load_review_list(path, error, warnings, true))
	{
		QMessageBox::warning(this, tr("Load Review List"), error);
		return;
	}
	if (!warnings.isEmpty())
	{
		QStringList shown = warnings.mid(0, 15);
		if (warnings.size() > shown.size())
		{
			shown << tr("… and %1 more.").arg(warnings.size() - shown.size());
		}
		QMessageBox::information(this, tr("Load Review List"),
				tr("The review list was loaded, with these problems:\n\n%1").arg(shown.join("\n")));
	}
	d_tree->setFocus(Qt::OtherFocusReason);
}


std::vector<std::shared_ptr<GPlatesAppLogic::ModelIssueProvider>>
GPlatesQtWidgets::ProblemsDock::get_scan_providers() const
{
	std::vector<std::shared_ptr<GPlatesAppLogic::ModelIssueProvider>> providers;
	for (const std::shared_ptr<GPlatesAppLogic::ModelIssueProvider> &provider :
		GPlatesAppLogic::ModelIssueRegistry::instance().get_providers())
	{
		if (provider->supports_time_range_scan())
		{
			providers.push_back(provider);
		}
	}
	return providers;
}


boost::optional<double>
GPlatesQtWidgets::ProblemsDock::get_oldest_model_time() const
{
	// How far back the topologies go: the age below which 99.9 % of the topology hand-offs
	// (begin/end times) lie - not the very oldest, as a few stray valid times (eg, one feature
	// beginning at 1565 Ma in a 250 Ma model) would make the default scan far too long.
	const std::vector<GPlatesGui::RotationNavigation::HandOffAge> ages =
			GPlatesGui::RotationNavigation::get_hand_off_ages(d_view_state.get_visual_layers());
	unsigned int total = 0;
	for (const GPlatesGui::RotationNavigation::HandOffAge &age : ages)
	{
		total += age.num_begin + age.num_end;
	}
	if (total == 0)
	{
		return boost::none;
	}
	const double threshold = 0.999 * total;
	unsigned int cumulative = 0;
	for (const GPlatesGui::RotationNavigation::HandOffAge &age : ages)  // young to old
	{
		cumulative += age.num_begin + age.num_end;
		if (cumulative >= threshold)
		{
			return age.age;
		}
	}
	return ages.back().age;
}


void
GPlatesQtWidgets::ProblemsDock::choose_scan_time_range()
{
	const std::vector<std::shared_ptr<GPlatesAppLogic::ModelIssueProvider>> providers = get_scan_providers();
	if (providers.empty() || d_scan.running)
	{
		return;
	}

	const boost::optional<double> oldest = get_oldest_model_time();
	const double default_end = oldest ? std::ceil(oldest.get()) : 200.0;

	QSettings settings;
	const double from = settings.value(SETTINGS_SCAN_FROM, 0.0).toDouble();
	bool to_ok = false;
	double to = settings.value(SETTINGS_SCAN_TO, "oldest").toDouble(&to_ok);
	if (!to_ok)
	{
		to = default_end;
	}
	const double step = settings.value(SETTINGS_SCAN_STEP, 10.0).toDouble();

	QDialog dialog(this);
	dialog.setWindowTitle(tr("Scan Time Range"));
	QFormLayout *form = new QFormLayout(&dialog);

	QStringList provider_names;
	for (const auto &provider : providers)
	{
		provider_names << provider->name();
	}
	QLabel *intro = new QLabel(tr("Check for problems at every step from one time to another "
			"(the reconstruction time is not changed).<br><span style=\"color:gray\">Checks: %1</span>")
			.arg(provider_names.join(", ").toHtmlEscaped()), &dialog);
	intro->setWordWrap(true);
	form->addRow(intro);

	auto make_spin_box =
			[&dialog](double value, double minimum, const QString &suffix)
			{
				QDoubleSpinBox *spin_box = new QDoubleSpinBox(&dialog);
				spin_box->setDecimals(2);
				spin_box->setRange(minimum, 10000.0);
				spin_box->setValue(value);
				spin_box->setSuffix(suffix);
				return spin_box;
			};
	QDoubleSpinBox *from_spin_box = make_spin_box(from, 0.0, tr(" Ma"));
	QDoubleSpinBox *to_spin_box = make_spin_box(to, 0.0, tr(" Ma"));
	QDoubleSpinBox *step_spin_box = make_spin_box(step > 0 ? step : 10.0, 0.01, tr(" Myr"));
	form->addRow(tr("From:"), from_spin_box);
	form->addRow(tr("To:"), to_spin_box);
	form->addRow(tr("Step:"), step_spin_box);

	QLabel *summary = new QLabel(&dialog);
	summary->setStyleSheet("color: gray;");
	form->addRow(summary);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	buttons->button(QDialogButtonBox::Ok)->setText(tr("Scan"));
	QPushButton *whole_model_button = buttons->addButton(tr("Whole Model"), QDialogButtonBox::ResetRole);
	whole_model_button->setEnabled(bool(oldest));
	whole_model_button->setToolTip(oldest
			? tr("0 to %1 Ma (as far back as the topologies go)").arg(format_time(default_end))
			: tr("No topologies are loaded"));
	QObject::connect(whole_model_button, &QPushButton::clicked, &dialog,
			[=]() { from_spin_box->setValue(0.0); to_spin_box->setValue(default_end); });
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	form->addRow(buttons);

	auto update_summary =
			[=]()
			{
				const double begin = from_spin_box->value();
				const double end = to_spin_box->value();
				const double time_step = step_spin_box->value();
				const int num_steps = end >= begin && time_step > 0
						? static_cast<int>(std::floor((end - begin) / time_step + 1e-9)) + 1
						: 0;
				QString text = tr("%n time(s)", "", num_steps);
				if (oldest)
				{
					text += tr(" · the topologies go back to about %1 Ma").arg(format_time(oldest.get()));
				}
				summary->setText(text);
				buttons->button(QDialogButtonBox::Ok)->setEnabled(num_steps > 0 && num_steps <= MAX_SCAN_STEPS);
			};
	for (QDoubleSpinBox *spin_box : { from_spin_box, to_spin_box, step_spin_box })
	{
		QObject::connect(spin_box, static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged),
				&dialog, update_summary);
	}
	update_summary();

	if (dialog.exec() != QDialog::Accepted)
	{
		return;
	}

	const double begin_time = from_spin_box->value();
	const double end_time = to_spin_box->value();
	const double time_step = step_spin_box->value();
	settings.setValue(SETTINGS_SCAN_FROM, begin_time);
	// "To" at the model's oldest time is remembered as "oldest", so another model gets its own.
	settings.setValue(SETTINGS_SCAN_TO,
			std::fabs(end_time - default_end) < TIME_EPSILON ? QVariant(QString("oldest")) : QVariant(end_time));
	settings.setValue(SETTINGS_SCAN_STEP, time_step);

	start_scan(begin_time, end_time, time_step);
}


void
GPlatesQtWidgets::ProblemsDock::start_scan(
		double begin_time,
		double end_time,
		double time_step)
{
	d_scan = Scan();
	d_scan.begin_time = begin_time;
	d_scan.end_time = end_time;
	d_scan.time_step = time_step;
	d_scan.providers = get_scan_providers();
	const int num_steps = static_cast<int>(std::floor((end_time - begin_time) / time_step + 1e-9)) + 1;
	for (int i = 0; i < num_steps && i < MAX_SCAN_STEPS; ++i)
	{
		d_scan.times.push_back(begin_time + i * time_step);
	}
	if (d_scan.times.empty() || d_scan.providers.empty())
	{
		return;
	}
	if (end_time - d_scan.times.back() > TIME_EPSILON && d_scan.times.size() < static_cast<std::size_t>(MAX_SCAN_STEPS))
	{
		d_scan.times.push_back(end_time);  // the range's end, if the steps don't land on it
	}
	d_scan.running = true;
	d_scan.last_rebuild.start();
	d_scan_mode = true;

	rebuild_entries();
	rebuild_tree();
	update_scan_controls();
	QTimer::singleShot(0, this, &ProblemsDock::scan_next_step);
}


void
GPlatesQtWidgets::ProblemsDock::scan_next_step()
{
	if (!d_scan.running)
	{
		return;
	}
	if (d_scan.cancelled || d_scan.next_index >= d_scan.times.size())
	{
		finish_scan();
		return;
	}

	// One time step (all providers) per event-loop turn, so the panel stays responsive.
	const double time = d_scan.times[d_scan.next_index];
	for (const std::shared_ptr<GPlatesAppLogic::ModelIssueProvider> &provider : d_scan.providers)
	{
		std::vector<GPlatesAppLogic::ModelIssue> issues;
		try
		{
			issues = provider->collect_issues_over_time_range(d_application_state, time, time, d_scan.time_step);
		}
		catch (const std::exception &exception)
		{
			d_scan.errors << tr("%1 at %2 Ma: %3").arg(provider->name(), format_time(time), QString::fromUtf8(exception.what()));
		}
		catch (...)
		{
			d_scan.errors << tr("%1 at %2 Ma failed").arg(provider->name(), format_time(time));
		}

		const QString provider_name = provider->name();
		for (GPlatesAppLogic::ModelIssue &issue : issues)
		{
			if (!issue.time)
			{
				issue.time = time;
			}
			Entry entry;
			entry.issue = issue;
			entry.provider = provider.get();
			entry.provider_name = provider_name;
			entry.key = make_entry_key(provider_name, issue);
			entry.collected_at_time = time;
			d_scan.entries.push_back(entry);
		}
	}
	++d_scan.next_index;

	// Show what has been found so far, now and then.
	if (d_scan.last_rebuild.elapsed() > 500)
	{
		rebuild_entries();
		rebuild_tree();
		d_scan.last_rebuild.restart();
	}
	update_scan_controls();

	QTimer::singleShot(0, this, &ProblemsDock::scan_next_step);
}


void
GPlatesQtWidgets::ProblemsDock::cancel_scan()
{
	if (d_scan.running)
	{
		d_scan.cancelled = true;
	}
}


void
GPlatesQtWidgets::ProblemsDock::finish_scan()
{
	d_scan.running = false;
	rebuild_entries();
	rebuild_tree();
	update_scan_controls();
}


void
GPlatesQtWidgets::ProblemsDock::clear_scan()
{
	if (d_scan.running)
	{
		return;
	}
	d_scan = Scan();
	d_scan_mode = false;
	update_scan_controls();
	collect_now();  // the current time's problems again
}


bool
GPlatesQtWidgets::ProblemsDock::eventFilter(
		QObject *watched,
		QEvent *event)
{
	if (watched == d_tree && event->type() == QEvent::Resize)
	{
		update_column_visibility();
	}
	else if (watched == d_filter_edit && event->type() == QEvent::KeyPress)
	{
		// Down from the filter box goes into the list.
		QKeyEvent *key_event = static_cast<QKeyEvent *>(event);
		if (key_event->key() == Qt::Key_Down)
		{
			d_tree->setFocus(Qt::TabFocusReason);
			if (!d_tree->currentItem())
			{
				const QList<QTreeWidgetItem *> items = get_issue_items();
				if (!items.isEmpty())
				{
					d_tree->setCurrentItem(items.front());
				}
			}
			return true;
		}
	}
	return DockWidget::eventFilter(watched, event);
}

