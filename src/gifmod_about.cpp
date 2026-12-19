// Help > About for the GIFMod app (GUI build only; tools/ohq_run does not use it).
#include "gifmodui.h"
#include "gifmod_version.h"
#include "aboutdialog.h"
#include <QString>
void gifmodui::ConfigureAbout(AboutDialog *dialog, const QString &engineVersion)
{
    const QString version = GIFMOD_VERSION;
    dialog->SetTitle("GIFMod");
    dialog->SetVersion(version);
    dialog->SetAboutText(
        "<h2>GIFMod</h2>"
        "<p><b>Version:</b> " + version + "</p>"
        "<p>GIFMod's blocks, connectors, evapotranspiration models, water quality, experiments "
        "and inverse modeling, running on the OpenHydroQual engine (version " + engineVersion.toHtmlEscaped() + "). "
        "It opens and saves GIFMod (.GIFM) files, and File &gt; Export to OpenHydroQual writes models "
        "that OpenHydroQual opens.</p>"
        "<p>Copyright &copy; 2020-2026 Arash Massoudieh</p>"
        "<p><a href=\"https://github.com/ArashMassoudieh/GIFMod-OHQ\">github.com/ArashMassoudieh/GIFMod-OHQ</a></p>");
    dialog->SetLicenseText(
        "<h3>GIFMod</h3>"
        "<p>GIFMod is released under the MIT License.</p>"
        "<h3>OpenHydroQual</h3>"
        "<p>This program is built on OpenHydroQual's engine and user interface, which are free software "
        "under the GNU Affero General Public License v3.0 (or any later version). "
        "Copyright &copy; 2025 EnviroInformatics, LLC.</p>"
        "<p>This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; "
        "without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.</p>");
    dialog->SetCreditsText(
        "<h3>Development</h3>"
        "<p><b>Arash Massoudieh</b>: GIFMod and OpenHydroQual</p>"
        "<h3>Third-party libraries</h3>"
        "<ul><li>Qt</li><li>Armadillo</li><li>GSL</li><li>OpenBLAS</li><li>JsonCpp</li></ul>");
    dialog->AppendText("Plugins added:");
}
