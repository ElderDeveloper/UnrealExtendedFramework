// Copyright Moon Punch Games. All Rights Reserved.
// Minimal inputs and output collectors for the real ModuleRules constructors.
// This deliberately does not implement UBT discovery, INI merging, project generation or UPL.
using System;
using System.IO;
using System.Collections.Generic;

namespace EpicGames.Core
{
    public class FileReference { public DirectoryInfo Directory; }
}

namespace UnrealBuildTool
{
    public enum TargetType { Game, Client, Editor, Server }
    public enum UnrealTargetPlatform { Linux, Win64, Android, IOS }
    public enum UnrealTargetConfiguration { Development, Shipping }
    public enum ConfigHierarchyType { Engine }
    public class BuildException : Exception { public BuildException(string message) : base(message) {} }
    public class ReadOnlyTargetRules
    {
        public TargetType Type = TargetType.Game;
        public UnrealTargetPlatform Platform;
        public UnrealTargetConfiguration Configuration;
        public string CustomConfig = "", Name = "MetaTrial";
        public EpicGames.Core.FileReference ProjectFile;
        public List<string> EnablePlugins = new(), DisablePlugins = new();
    }
    public class ConfigHierarchy
    {
        public Dictionary<(string,string), string> Entries = new();
        public bool GetString(string section, string key, out string value) => Entries.TryGetValue((section,key),out value);
        public bool GetBool(string section, string key, out bool value)
        {
            GetString(section,key,out var raw);
            return bool.TryParse(raw,out value);
        }
    }
    public static class ConfigCache
    {
        public static ConfigHierarchy Selected = new();
        public static ReadOnlyTargetRules Expected;
        public static ConfigHierarchy ReadHierarchy(ConfigHierarchyType kind, DirectoryInfo dir,
            UnrealTargetPlatform platform, string variant)
        {
            if (dir != Expected.ProjectFile.Directory || platform != Expected.Platform || variant != Expected.CustomConfig)
                throw new InvalidOperationException("The target config was read for the wrong variant");
            return Selected;
        }
    }
    public class ModuleRules
    {
        public enum PCHUsageMode { UseExplicitOrSharedPCHs }
        public PCHUsageMode PCHUsage;
        public bool bEnableObjCAutomaticReferenceCounting;
        public class Framework
        {
            public enum FrameworkMode { LinkAndCopy }
            public string Id;
            public Framework(string name, string path, FrameworkMode mode) { Id = name; }
        }
        public class Receipt : List<(string Kind, string Path)>
        {
            public void Add(string kind,string path) => Add((kind,path));
        }
        public string ModuleDirectory;
        public List<string> PublicDependencyModuleNames = new(), PrivateDependencyModuleNames = new(),
            PublicSystemLibraries = new(), PublicFrameworks = new(), PrivateDefinitions = new(), ExternalDependencies = new();
        public Receipt AdditionalPropertiesForReceipt = new();
        public List<Framework> PublicAdditionalFrameworks = new();
        public ModuleRules(ReadOnlyTargetRules target)
        {
            ModuleDirectory = Path.Combine(Environment.GetEnvironmentVariable("EMETA_SOURCE"), GetType().Name);
        }
    }
}
