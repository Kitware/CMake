/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmWIXDirectoriesSourceWriter.h"

#include <cmext/string_view>

#include "cmStringAlgorithms.h"

cmWIXDirectoriesSourceWriter::cmWIXDirectoriesSourceWriter(
  unsigned long wixVersion, cmCPackLog* logger, std::string const& filename,
  GuidType componentGuidType, cmWIXInstallScope installScope,
  std::string componentKeysRegistryPath)
  : cmWIXSourceWriter(wixVersion, logger, filename, componentGuidType)
  , ComponentKeysRegistryPath(std::move(componentKeysRegistryPath))
{
  switch (installScope) {
    case cmWIXInstallScope::PER_USER:
      this->PerUserInstall = true;
      break;
    case cmWIXInstallScope::PER_MACHINE:
    case cmWIXInstallScope::PER_USER_OR_MACHINE:
    case cmWIXInstallScope::NONE:
      this->PerUserInstall = false;
      break;
    default:
      cmCPackLogger(cmCPackLog::LOG_ERROR,
                    "Unhandled install scope value, this is a CPack Bug."_s);
      break;
  }
}

void cmWIXDirectoriesSourceWriter::EmitStartMenuFolder(
  std::string const& startMenuFolder)
{
  BeginElement_StandardDirectory();
  AddAttribute("Id", "ProgramMenuFolder");

  if (startMenuFolder != "."_s) {
    BeginElement("Directory");
    AddAttribute("Id", "PROGRAM_MENU_FOLDER");
    AddAttribute("Name", startMenuFolder);
    EndElement("Directory");
  }

  EndElement_StandardDirectory();
}

void cmWIXDirectoriesSourceWriter::EmitDesktopFolder()
{
  BeginElement_StandardDirectory();
  AddAttribute("Id", "DesktopFolder");
  if (this->WixVersion == 3) {
    AddAttribute("Name", "Desktop");
  }
  EndElement_StandardDirectory();
}

void cmWIXDirectoriesSourceWriter::EmitStartupFolder()
{
  BeginElement_StandardDirectory();
  AddAttribute("Id", "StartupFolder");
  if (this->WixVersion == 3) {
    AddAttribute("Name", "Startup");
  }
  EndElement_StandardDirectory();
}

std::optional<std::string>
cmWIXDirectoriesSourceWriter::EmitRemoveFolderComponentOnUserInstall(
  std::string const& directoryId)
{
  if (!this->PerUserInstall) {
    return {};
  }

  BeginElement("Component");

  std::string componentId = directoryId + "_RemoveFolderComponent";
  AddAttribute("Id", componentId);
  AddAttribute("Guid", CreateGuidFromComponentId(componentId));

  BeginElement("RemoveFolder");
  AddAttribute("Id", directoryId + "_RemoveFolder");
  AddAttribute("Directory", directoryId);
  AddAttribute("On", "uninstall");
  EndElement("RemoveFolder");

  // Need a keyPath for the component
  BeginElement("RegistryValue");

  AddAttribute("Root", "HKCU");
  AddAttribute("Key", this->ComponentKeysRegistryPath);
  AddAttribute("Name", componentId);
  AddAttribute("Type", "string");
  AddAttribute("Value", "1");
  AddAttribute("KeyPath", "yes");

  EndElement("RegistryValue");

  EndElement("Component");

  return componentId;
}

cmWIXDirectoriesSourceWriter::InstallationPrefixDirectory
cmWIXDirectoriesSourceWriter::BeginInstallationPrefixDirectory(
  std::string const& programFilesFolderId,
  std::string const& installRootString)
{
  InstallationPrefixDirectory installationPrefixDirectory;
  if (!programFilesFolderId.empty()) {
    installationPrefixDirectory.HasStandardDirectory = true;
    this->BeginElement_StandardDirectory();
    AddAttribute("Id", programFilesFolderId);
  }

  std::vector<std::string> installRoot;

  cmSystemTools::SplitPath(installRootString, installRoot);

  if (!installRoot.empty() && installRoot.back().empty()) {
    installRoot.pop_back();
  }

  for (size_t i = 1; i < installRoot.size(); ++i) {
    ++installationPrefixDirectory.Depth;
    BeginElement("Directory");

    if (i == installRoot.size() - 1) {
      AddAttribute("Id", "INSTALL_ROOT");
    } else {
      AddAttribute("Id", cmStrCat("INSTALL_PREFIX_"_s, i));
    }

    AddAttribute("Name", installRoot[i]);
  }

  return installationPrefixDirectory;
}

void cmWIXDirectoriesSourceWriter::EndInstallationPrefixDirectory(
  InstallationPrefixDirectory installationPrefixDirectory)
{
  for (size_t i = 0; i < installationPrefixDirectory.Depth; ++i) {
    EndElement("Directory");
  }
  if (installationPrefixDirectory.HasStandardDirectory) {
    this->EndElement_StandardDirectory();
  }
}
