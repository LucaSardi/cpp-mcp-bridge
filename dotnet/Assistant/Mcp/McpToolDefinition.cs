using System.Text.Json.Nodes;
using Assistant.Contracts;

namespace Assistant.Mcp
{
    /// <summary>
    /// Builds the MCP "Tool" object (what tools/list returns) from a native tool descriptor.
    /// The shape matches ModelContextProtocol.Protocol.Tool in the C# SDK.
    /// </summary>
    public static class McpToolDefinition
    {
        public static JsonObject FromDescriptor(ToolDescriptor descriptor)
        {
            var tool = new JsonObject();
            tool["name"] = descriptor.Name;
            if (descriptor.Title != null) tool["title"] = descriptor.Title;
            tool["description"] = descriptor.Description;
            tool["inputSchema"] = SchemaNormalizer.Normalize(descriptor.InputSchemaJson);
            if (descriptor.OutputSchemaJson != null) tool["outputSchema"] = SchemaNormalizer.Normalize(descriptor.OutputSchemaJson);

            var annotations = BuildAnnotations(descriptor.Annotations);
            if (annotations != null) tool["annotations"] = annotations;

            if (descriptor.Icons.Count > 0)
            {
                var icons = new JsonArray();
                foreach (var icon in descriptor.Icons)
                {
                    var i = new JsonObject();
                    i["src"] = icon.Src;
                    if (icon.MimeType != null) i["mimeType"] = icon.MimeType;
                    if (icon.Sizes.Count > 0)
                    {
                        var sizes = new JsonArray();
                        foreach (var size in icon.Sizes) sizes.Add(size);
                        i["sizes"] = sizes;
                    }
                    if (icon.Theme != null) i["theme"] = icon.Theme;
                    icons.Add(i);
                }
                tool["icons"] = icons;
            }

            if (descriptor.MetaJson != null) tool["_meta"] = JsonNode.Parse(descriptor.MetaJson);
            return tool;
        }

        private static JsonObject BuildAnnotations(ToolAnnotationsInfo info)
        {
            if (info == null || info.IsEmpty) return null;

            var annotations = new JsonObject();
            if (info.Title != null) annotations["title"] = info.Title;
            if (info.ReadOnlyHint.HasValue) annotations["readOnlyHint"] = info.ReadOnlyHint.Value;
            if (info.DestructiveHint.HasValue) annotations["destructiveHint"] = info.DestructiveHint.Value;
            if (info.IdempotentHint.HasValue) annotations["idempotentHint"] = info.IdempotentHint.Value;
            if (info.OpenWorldHint.HasValue) annotations["openWorldHint"] = info.OpenWorldHint.Value;
            return annotations;
        }

        // The same with the real SDK (ModelContextProtocol.Protocol.Tool):
        // see SdkToolFactory.ToSdkTool in RealSdk/SdkNativeMcpTools.cs.
    }
}
