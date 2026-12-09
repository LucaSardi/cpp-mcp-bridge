using System;

namespace Assistant.Contracts
{
    /// <summary>
    /// A tool as registered on the native port: MCP metadata plus JSON Schemas as text.
    /// Plain constructor + get-only properties, so C++/CLI can create it (C++/CLI cannot set
    /// C# init-only properties).
    /// </summary>
    public sealed class ToolDescriptor
    {
        public ToolDescriptor(
            string name,
            string title,
            string description,
            ToolAnnotationsInfo annotations,
            string inputSchemaJson,
            string outputSchemaJson)
        {
            if (string.IsNullOrEmpty(name)) throw new ArgumentException("Tool name is required.", nameof(name));
            if (string.IsNullOrEmpty(inputSchemaJson)) throw new ArgumentException("Input schema is required.", nameof(inputSchemaJson));

            Name = name;
            Title = title;
            Description = description ?? string.Empty;
            Annotations = annotations ?? ToolAnnotationsInfo.None;

            InputSchemaJson = inputSchemaJson;
            OutputSchemaJson = outputSchemaJson;
        }

        /// <summary>Unique tool name, e.g. "get_walls".</summary>
        public string Name { get; }

        /// <summary>Display name, e.g. "Get walls"; null if not set.</summary>
        public string Title { get; }

        /// <summary>What the model reads to decide when and how to call the tool.</summary>
        public string Description { get; }

        public ToolAnnotationsInfo Annotations { get; }


        /// <summary>JSON Schema of the arguments, exactly as generated on the C++ side.</summary>
        public string InputSchemaJson { get; }

        /// <summary>JSON Schema of the result; null if the tool does not declare one.</summary>
        public string OutputSchemaJson { get; }
    }

    /// <summary>MCP tool annotations. Null means "not specified".</summary>
    public sealed class ToolAnnotationsInfo
    {
        public static readonly ToolAnnotationsInfo None = new ToolAnnotationsInfo(null, null, null, null, null);

        public ToolAnnotationsInfo(string title, bool? readOnlyHint, bool? destructiveHint, bool? idempotentHint, bool? openWorldHint)
        {
            Title = title;
            ReadOnlyHint = readOnlyHint;
            DestructiveHint = destructiveHint;
            IdempotentHint = idempotentHint;
            OpenWorldHint = openWorldHint;
        }

        public string Title { get; }
        public bool? ReadOnlyHint { get; }
        public bool? DestructiveHint { get; }
        public bool? IdempotentHint { get; }
        public bool? OpenWorldHint { get; }

        public bool IsEmpty =>
            Title == null && ReadOnlyHint == null && DestructiveHint == null && IdempotentHint == null && OpenWorldHint == null;
    }
}
