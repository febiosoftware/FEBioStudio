/*This file is part of the FEBio Studio source code and is licensed under the MIT license
listed below.

See Copyright-FEBio-Studio.txt for details.

Copyright (c) 2021 University of Utah, The Trustees of Columbia University in
the City of New York, and others.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.*/

#include "stdafx.h"
#include "MainWindow.h"
#include "ui_mainwindow.h"
#include "ModelDocument.h"
#include "DlgRun.h"
#include "DlgFEBioOptimize.h"
#include <FSCore/FSDir.h>
#include <QMessageBox>
#include <QFileDialog>
#include <QtCore/QTimer>
#include "DlgFEBioInfo.h"
#include "DlgPluginRepo.h"
#include <FEBioMonitor/DlgMonitorSettings.h>
#include <FEBioMonitor/FEBioMonitorDoc.h>
#include "DlgCreatePlugin.h"
#include "DlgStartThread.h"
#include <FEBio/FEBioExport4.h> // for ProgressTracker
#include <QDebug>
#include "DlgAddPhysicsItem.h"
#include <FEBioLink/FEBioClass.h>
#include <FEBioRun/FEBioRun.h>
#include "FEBioThread.h"
#include "FEBioStudyReportDoc.h"


void CMainWindow::on_actionFEBioRun_triggered()
{
	// First, check that a job is not running yet
	if (ui->m_jobManager->IsJobRunning())
	{
		QMessageBox::information(this, "FEBio Studio", "An FEBio job is already running.\nYou must wait till the job is finished or stop it.");
		return;
	}

	// name of last job that was run
	static QString lastJobName;

	// these will store defaults for job name, job path, and previous job list
	QString defaultJobName;
	QString defaultJobPath;

	// get the document
	CDocument* doc = GetDocument();
	CModelDocument* modelDoc = dynamic_cast<CModelDocument*>(doc);

	// get default name and path
	if (doc)
	{
		// make sure that docFolder is valid
		QString docFolder = QString::fromStdString(doc->GetDocFolder());
		if (docFolder.isEmpty())
		{
			QMessageBox::warning(this, "Run FEBio", "You have to save the model before you can run it in FEBio.");
			return;
		}

		defaultJobName = QString::fromStdString(doc->GetDocFileName());
		defaultJobPath = docFolder;
	}

    std::vector<CFEBioJob*> jobs;

	// fill in job list
	if (modelDoc)
	{
		QString docName = QString::fromStdString(modelDoc->GetDocFileBase());
		QString docFolder = QString::fromStdString(modelDoc->GetDocFolder());

		// make sure that docFolder is valid
		if (docFolder.isEmpty())
		{
			QMessageBox::warning(this, "Run FEBio", "You have to save the model before you can run it in FEBio.");
			return;
		}

		// By default, the job path will be the project folder
		defaultJobPath = QDir::toNativeSeparators(docFolder + "/jobs");
        defaultJobName = docName;

        for (int i = 0; i < modelDoc->FEBioJobs(); ++i)
        {
            jobs.push_back(modelDoc->GetFEBioJob(i));
        }
	}

	// this keeps track of the FEBio selection that was used last
	static int lastLaunchConfigIndex = 0;
    static bool showAdvancedSettings = false;
	static bool generateReport = false;

	// setup the run dialog
	CDlgRun dlg(this, jobs);
	dlg.SetLaunchConfig(ui->m_settings.m_launch_configs, lastLaunchConfigIndex);
    dlg.ShowAdvancedSettings(showAdvancedSettings);
	dlg.SetGenerateReport(generateReport);
	dlg.SetWorkingDirectory(defaultJobPath);

    if(jobs.empty())
    {
        dlg.SetJobName(defaultJobName);
    }
    else
    {
        dlg.SetCurrentJob(lastJobName);
    }

	if (modelDoc == nullptr)
	{
		dlg.ShowFEBioSaveOptions(false);
		dlg.EnableJobSettings(false);
	}

	if (dlg.exec())
	{
        CFEBioJob* job = nullptr;

        std::string jobName = dlg.GetJobName().toStdString();

        // store the name of the job
        lastJobName = jobName.c_str();

		generateReport = dlg.GenerateReport();

        if(modelDoc)
        {
            // see if a job with this name already exists
            job = modelDoc->FindFEBioJob(jobName);
        }

        if(!job)
        {
            QString jobPath = dlg.GetWorkingDirectory();
            QDir modelDir(QString::fromStdString(doc->GetDocFolder()));
		    string relPath = modelDir.relativeFilePath(jobPath).toStdString();

            job = new CFEBioJob(doc, jobName, relPath);

			if (modelDoc)
			{
				modelDoc->AddFEbioJob(job);
			}
        }

		job->m_generateReport = dlg.GenerateReport();

        dlg.GetJobInfo(job);

        // show it in the model viewer
        UpdateModel(job);

        std::string jobPath = job->GetWorkingDirectory();
		if (jobPath.empty())
		{
			jobPath = dlg.GetWorkingDirectory().toStdString();
		}

		// do string replacement
		QString absDir = QString::fromStdString(FSDir::expandMacros(jobPath));

		// create job directory if it doesn't exist.
		if (!QFile(absDir).exists())
		{
			bool b = QDir(absDir).mkpath(absDir);
			if (b == false)
			{
				QMessageBox::critical(this, "FEBioStudio", "Failed creating working directory.\nCannot run job.");
				return;
			}
		}

		// for default jobs we want to change the working directory to the jobs folder
		QDir::setCurrent(absDir);

		// update with the selected launch configuration index
		lastLaunchConfigIndex = dlg.GetLaunchConfig();

		// do a model check
		if (modelDoc && (DoModelCheck(modelDoc) == false)) return;

		if (modelDoc) modelDoc->AppendChangeLog(QString("Started job %1").arg(QString::fromStdString(job->GetName())));

		if (doc)
		{
			// auto-save the document
			if (dlg.DoAutoSave() && doc->IsModified())
			{
				AddLogEntry(QString("saving %1 ...").arg(QString::fromStdString(doc->GetDocFilePath())));
				bool b = doc->SaveDocument();
				UpdateTab(doc);
				AddLogEntry(b ? "success\n" : "FAILED\n");
			}
		}

        showAdvancedSettings = dlg.AdvancedSettingsShown();

		// export to FEBio
		if (modelDoc)
		{
			string febFile = job->GetFEBFileName(false);

			// see if the feb file already exists
			QFile file(QString::fromStdString(febFile));
			if (file.exists())
			{
				QString jobName = QString::fromStdString(job->GetName());
				QString msg = QString("The job \"%1\" was already run. Re-running it may overwrite existing results.\nDo you want to continue?").arg(jobName);
				int n = QMessageBox::warning(this, "Run FEBio", msg, QMessageBox::Yes, QMessageBox::No);
				if (n != QMessageBox::Yes) return;
			}

			// save the FEBio file
			if (ExportFEBioFile(modelDoc, febFile, 0x0400, job->m_allowMixedMesh, job->m_plotCompression) == false)
			{
				return;
			}
		}

		// run the job
		if (CFEBioJob::GetActiveJob())
		{
			QMessageBox::critical(this, "FEBio Studio", "Cannot start job since a job is already running");
			return;
		}

		// clear output for next job
		ClearOutput();
		ShowLogPanel();
		ui->logPanel->ShowLog(CLogPanel::FEBIO_LOG);

		UpdateTab(job->GetDocument());
		// start the job
		if (ui->m_jobManager->StartJob(job, ui->m_settings.m_launch_configs.at(lastLaunchConfigIndex)) == false)
		{
			QMessageBox::critical(this, "FEBio Studio", "Failed to start job!");
		}

		UpdateModel(job, false);

		// start a time to measure progress
		QTimer::singleShot(100, this, SLOT(checkJobProgress()));
	}
}

class ExportFEBioThread : public CustomThread
{
public:
	ExportFEBioThread(CMainWindow* wnd, CModelDocument* doc, const std::string& febFile) : m_wnd(wnd), m_doc(doc), m_fileName(febFile) {}

	void run() override
	{
		bool b = m_wnd->ExportFEBioFile(m_doc, m_fileName, 0x0400, false, false, &m_prg);
		emit resultReady(b);
	}

	void stop() override
	{
		m_prg.cancel = true;
	}

	bool hasProgress() override { return true; }

	double progress() override { return 100.0 * m_prg.pct; }

	const char* currentTask() override { return m_prg.sztask; }

private:
	CMainWindow* m_wnd;
	CModelDocument* m_doc;
	std::string m_fileName;
	ProgressTracker m_prg;
};

void CMainWindow::on_actionFEBioMonitor_triggered()
{
	if (dynamic_cast<FEBioMonitorDoc*>(GetDocument()))
	{
		QMessageBox::information(this, "FEBio Studio", "The FEBio Monitor is already running.");
		return;
	}

	if (CFEBioJob::GetActiveJob())
	{
		QMessageBox::critical(this, "FEBio Studio", "Cannot start job since a job is already running");
		return;
	}

	CModelDocument* modelDoc = GetModelDocument();
	if (modelDoc == nullptr)
	{
		QMessageBox::information(this, "FEBio Monitor", "No document open.");
		return;
	}

	QString docFolder = QString::fromStdString(modelDoc->GetDocFolder());
	if (docFolder.isEmpty())
	{
		QMessageBox::warning(this, "Run FEBio", "You have to save the model before you can run it in FEBio.");
		return;
	}

	QString docName = QString::fromStdString(modelDoc->GetDocFileBase());
	QString jobPath = docFolder + "/jobs";

	QStringList jobList;
	for (int i = 0; i < modelDoc->FEBioJobs(); ++i)
	{
		CFEBioJob* job = modelDoc->GetFEBioJob(i);
		QString jobNamei = QString::fromStdString(job->GetName());
		jobList.append(jobNamei);
	}

	// we'll take the last job's name or create a new one if the job list is empty
	QString jobName;
	if (jobList.empty())
	{
		// create a name for this job
		jobName = docName;
	}
	else if (jobName.isEmpty())
	{
		jobName = jobList.last();
	}
		
	std::unique_ptr<FEBioMonitorDoc> monitorDoc(new FEBioMonitorDoc(this));
	CDlgMonitorSettings dlg(monitorDoc.get(), this);
	dlg.SetJobList(jobList);
	dlg.SetWorkingDirectory(jobPath);
	dlg.SetJobName(jobName);

	if (dlg.exec())
	{
		// get the working directory and job name
		jobPath = dlg.GetWorkingDirectory();
		jobName = dlg.GetJobName();

		// do string replacement
		QString absDir = QString::fromStdString(FSDir::expandMacros(jobPath.toStdString()));

		// create job directory if it doesn't exist.
		if (!QFile(absDir).exists())
		{
			bool b = QDir(absDir).mkpath(absDir);
			if (b == false)
			{
				QMessageBox::critical(this, "FEBioStudio", "Failed creating working directory.\nCannot run job.");
				return;
			}
		}

		// for default jobs we want to change the working directory to the jobs folder
		QDir::setCurrent(absDir);

		// find the relative path with respect to the model's folder
		QDir modelDir(QString::fromStdString(modelDoc->GetDocFolder()));
		string relPath = modelDir.relativeFilePath(jobPath).toStdString();

		CFEBioJob* job = nullptr;
		if (modelDoc)
		{
			// see if a job with this name already exists
			job = modelDoc->FindFEBioJob(jobName.toStdString());
		}

		// if not, create a new job
		if (job == nullptr)
		{
			// create a new new job
			job = new CFEBioJob(modelDoc, jobName.toStdString(), relPath);

			if (modelDoc)
			{
				modelDoc->AddFEbioJob(job);
				// show it in the model viewer
				UpdateModel(job);
			}
		}
		else
		{
			job->SetWorkingDirectory(relPath);

			// show it in the model viewer
			UpdateModel(job);
		}

		job->m_writeNotes = true;
		job->m_allowMixedMesh = false;
		job->m_plotCompression = false;

		// do a model check
		if (DoModelCheck(modelDoc) == false) return;

		// auto-save the document
		if (modelDoc->IsModified())
		{
			AddLogEntry(QString("saving %1 ...").arg(QString::fromStdString(modelDoc->GetDocFilePath())));
			bool b = modelDoc->SaveDocument();
			UpdateTab(modelDoc);
			AddLogEntry(b ? "success\n" : "FAILED\n");
		}

		// export to FEBio
		string febFile = job->GetFEBFileName();

		// see if the feb file already exists
		QFile file(QString::fromStdString(febFile));
		if (file.exists())
		{
			QString msg = QString("The job \"%1\" was already run. Re-running it may overwrite existing results.\nDo you want to continue?").arg(jobName);
			int n = QMessageBox::warning(this, "Run FEBio", msg, QMessageBox::Yes, QMessageBox::No);
			if (n != QMessageBox::Yes)
			{
				return;
			}
		}

		// save the FEBio file
		CDlgStartThread runThread(this, new ExportFEBioThread(this, modelDoc, febFile));
		if (!runThread.exec())
		{
			QMessageBox::critical(this, "FEBio Studio", "Failed to export model to feb file.");
			return;
		}

		modelDoc->AppendChangeLog(QString("Started job %1").arg(QString::fromStdString(job->GetName())));
		UpdateModel(job, false);

		if (monitorDoc->RunJob(job) == false)
		{
			QMessageBox::critical(this, "FEBio Studio", "Failed to start job in FEBio Monitor.");
			return;
		}
		AddDocument(monitorDoc.get());
		monitorDoc.release();
	}
}

void CMainWindow::on_actionFEBioMonitorSettings_triggered()
{
	FEBioMonitorDoc* doc = dynamic_cast<FEBioMonitorDoc*>(GetDocument());
	if (doc == nullptr) return;

	if (doc->IsRunning() && !doc->IsPaused())
	{
		QMessageBox::information(this, "FEBio Studio", "Settings can only be changed when the job is paused.");
		return;
	}

	CDlgMonitorSettings dlg(doc, this);
	dlg.CanEditJob(false);
	dlg.exec();
}

void CMainWindow::on_actionFEBioContinue_triggered()
{
	if (dynamic_cast<FEBioMonitorDoc*>(GetDocument()))
	{
		FEBioMonitorDoc* doc = dynamic_cast<FEBioMonitorDoc*>(GetDocument());
		if (doc->IsRunning() && !doc->IsPaused())
		{
			QMessageBox::information(this, "FEBio Studio", "The current job is already running.");
			return;
		}
		else doc->ContinueJob();
	}
}

void CMainWindow::on_actionFEBioStop_triggered()
{
	// TODO: I want to hook up the febio monitor to the job manager, but not sure how yet
	//       so until then, I have to do it this way
	if (dynamic_cast<FEBioMonitorDoc*>(GetDocument()))
	{
		FEBioMonitorDoc* doc = dynamic_cast<FEBioMonitorDoc*>(GetDocument());
		if (doc->IsRunning() == false)
		{
			QMessageBox::information(this, "FEBio Studio", "No FEBio job is running.");
		}
		else
		{
			if (QMessageBox::question(this, "FEBio Studio", "Are you sure you want to stop the current job?") == QMessageBox::Yes)
			{
				doc->KillJob();
			}
		}
	}
	else
	{
		if (ui->m_jobManager->IsJobRunning())
		{
			ui->m_jobManager->KillJob();
		}
		else QMessageBox::information(this, "FEBio Studio", "No FEBio job is running.");
	}
}

void CMainWindow::on_actionFEBioPause_triggered()
{
	if (dynamic_cast<FEBioMonitorDoc*>(GetDocument()))
	{
		FEBioMonitorDoc* doc = dynamic_cast<FEBioMonitorDoc*>(GetDocument());
		if (doc->IsRunning() == false)
		{
			QMessageBox::information(this, "FEBio Studio", "No FEBio job is running.");
		}
		else doc->PauseJob();
	}
}

void CMainWindow::on_actionFEBioNext_triggered()
{
	if (dynamic_cast<FEBioMonitorDoc*>(GetDocument()))
	{
		FEBioMonitorDoc* doc = dynamic_cast<FEBioMonitorDoc*>(GetDocument());
		if (doc->IsRunning() == false)
		{
			QMessageBox::information(this, "FEBio Studio", "No FEBio job is running.");
		}
		else doc->AdvanceJob();
	}
}

void CMainWindow::on_actionFEBioCheck_triggered()
{
	CModelDocument* modelDoc = GetModelDocument();
	if (modelDoc) DoModelCheck(modelDoc, false);
}

void CMainWindow::RunOptimizationStudy(COptimizationStudy* study)
{
	// let's do some sanity checks
	if (study == nullptr) return;
	CModelDocument* modelDoc = GetModelDocument();
	if (modelDoc == nullptr) return;
	assert(study->GetDocument() == modelDoc);

	std::string filepath = modelDoc->GetDocFilePath();
	if (filepath.empty())
	{
		QMessageBox::warning(this, "FEBio Studio", "You must save the model first before you can run the study.");
		return;
	}

	QString name = QString::fromStdString(study->GetName());
	if (name.isEmpty())
	{
		QMessageBox::warning(this, "FEBio Studio", "Please give the study a valid name.");
		return;
	}

	QFileInfo fi(QString::fromStdString(filepath));
	if (!fi.exists() || !fi.isFile())
	{
		QMessageBox::warning(this, "FEBio Studio", "The model's file path is not valid. Please save the model in accessible location.");
		return;
	}

	// run the study
	CDlgStartThread dlg(this, new CFEBioStudyThread(modelDoc, study));
	if (dlg.exec())
	{
		QString msg = QString("The study \"%1\" completed successfully.").arg(name);
		QMessageBox::information(this, "FEBio Studio", msg);

		QString outfile = QString::fromStdString(study->GetOutputFileName());
		if (!outfile.isEmpty())
		{
			OpenFile(outfile);
		}
	}
}

bool CMainWindow::ConfigureOptimizationStudy(COptimizationStudy* study)
{
	CModelDocument* doc = dynamic_cast<CModelDocument*>(GetDocument());
	if (doc == nullptr) return false;

	CDlgFEBioOptimize dlg(this);
	dlg.SetFEBioOpt(study->Options());
	if (dlg.exec() == QDialog::Accepted)
	{
		FEBioOpt opt = dlg.GetFEBioOpt();
		study->SetOptions(opt);
		return true;
	}
	else
		return false;
}

void CMainWindow::on_actionFEBioOptimize_triggered()
{
	CModelDocument* doc = dynamic_cast<CModelDocument*>(GetDocument());
	if (doc == nullptr) return;

	COptimizationStudy* study = new COptimizationStudy(doc);
	QString Name = QString("Study%1").arg(doc->Studies() + 1);
	study->SetName(Name.toStdString());

	if (ConfigureOptimizationStudy(study))
	{
		doc->AddStudy(study);
		UpdateModel(study);
	}
	else delete study;
}

bool CMainWindow::ConfigureFEBioStudy(CFEBioStudy* study)
{
	if (study == nullptr) return false;

	QMessageBox::information(this, "FEBio Study", "The FEBio Study dialog is currently under development. Please check back in a future release.");

	return true;
}

void CMainWindow::RunFEBioStudy(CFEBioStudy* study)
{
	// let's do some sanity checks
	if (study == nullptr) return;
	CModelDocument* modelDoc = GetModelDocument();
	if (modelDoc == nullptr) return;
	assert(study->GetDocument() == modelDoc);

	std::string filepath = modelDoc->GetDocFilePath();
	if (filepath.empty())
	{
		QMessageBox::warning(this, "FEBio Studio", "You must save the model first before you can run the study.");
		return;
	}

	QString name = QString::fromStdString(study->GetName());
	if (name.isEmpty())
	{
		QMessageBox::warning(this, "FEBio Studio", "Please give the study a valid name.");
		return;
	}

	QFileInfo fi(QString::fromStdString(filepath));
	if (!fi.exists() || !fi.isFile())
	{
		QMessageBox::warning(this, "FEBio Studio", "The model's file path is not valid. Please save the model in accessible location.");
		return;
	}

	// clear output for next job
	ClearOutput();
	ShowLogPanel();
	ui->logPanel->ShowLog(CLogPanel::FEBIO_LOG);

	// run the study
	CDlgStartThread dlg(this, new CFEBioStudyThread(modelDoc, study));
	if (dlg.exec())
	{
		QString msg = QString("The study \"%1\" completed successfully.").arg(name);
		QMessageBox::information(this, "FEBio Studio", msg);

		QString outfile = QString::fromStdString(study->GetOutputFileName());
		if (!outfile.isEmpty())
		{
			OpenFEBioReportFile(outfile);
		}
	}
}

void CMainWindow::on_actionFEBioInfo_triggered()
{
	CDlgFEBioInfo dlg(this);
	dlg.exec();
}

void CMainWindow::on_actionPluginRepo_triggered()
{
	CDlgPluginRepo dlg(&ui->m_pluginManager, this);
	dlg.exec();
}

void CMainWindow::on_actionCreatePlugin_triggered()
{
	CDlgCreatePlugin dlg(this);
	if (dlg.exec())
	{
		ui->projectViewer->Update();
	}
}

void CMainWindow::on_actionFEBioTangent_triggered()
{
	CModelDocument* doc = dynamic_cast<CModelDocument*>(GetDocument());
	if (doc == nullptr) return;

	CDlgFEBioTangent dlg(this);
	if (dlg.exec() == QDialog::Accepted)
	{
		QString fileName = QFileDialog::getSaveFileName(this, "Save", "", "*.feb");
		if (fileName.isEmpty() == false)
		{
			try {
				FEBioTangentDiagnostic data = dlg.GetData();

				if (data.WriteDiagnosticFile(doc, fileName.toStdString()) == false)
				{
					QMessageBox::critical(this, "Generate FEBio Diagnostic file", "Something went terribly wrong!");
				}
				else
				{
					QMessageBox::information(this, "Generate FEBio Diagnostic file", "Success writing FEBio Tangent Diagnostic file!");
				}
			}
			catch (...)
			{
				QMessageBox::critical(this, "Generate FEBio Tangent Diagnostic", "Exception detection. Diagnostic file might be incorrect.");
			}
		}
	}
}

void CMainWindow::on_actionFEBioStudy_triggered()
{
	CModelDocument* doc = GetModelDocument();
	if (doc == nullptr) return;

	FSModel* fem = doc->GetFSModel();
	if (fem == nullptr) return;

	CDlgAddPhysicsItem dlg("Select Study", FETASK_ID, FEBio::GetBaseClassIndex("FECoreStudy"), fem, true, false, this);
	if (dlg.exec())
	{
		int id = dlg.GetClassID();
		if (id == -1) return;

		FSCoreStudy* study = FEBio::CreateFEBioClass<FSCoreStudy>(id, fem); assert(study);
		if (study)
		{
			FEBio::InitDefaultProps(study);

			std::string name = dlg.GetName();
			if (name.empty())
			{
				std::string base = (study->GetTypeString() ? study->GetTypeString() : "Study");
				int n = 1;
				do
				{
					std::stringstream ss; ss << base << n++;
					name = ss.str();
				} while (doc->FindStudyFromName(name) != nullptr);
			}

			CFEBioStudy* studyWrapper = new CFEBioStudy(doc, study);
			studyWrapper->SetName(name);

			doc->AddStudy(studyWrapper);
			UpdateModel(studyWrapper);
		}
	}
}
