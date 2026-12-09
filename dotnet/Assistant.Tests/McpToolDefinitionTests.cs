using System.Text.Json.Nodes;
using Assistant.Contracts;
using Assistant.Mcp;
using Xunit;

namespace Assistant.Tests
{
    public class McpToolDefinitionTests
    {
        [Fact]
        public void Maps_all_metadata_to_the_MCP_tool_shape()
        {
            var descriptor = new ToolDescriptor(
                "delete_wall",
                "Delete wall",
                "Deletes a wall.",
                new ToolAnnotationsInfo("Delete wall (annotation)", false, true, true, false),
                new[] { new ToolIconInfo("https://example.com/delete.png", "image/png", new[] { "48x48" }, "light") },
                "{\"com.example/category\":\"edit\"}",
                Descriptors.ReflectCppFlatSchema,
                Descriptors.ReflectCppFlatSchema);

            JsonObject tool = McpToolDefinition.FromDescriptor(descriptor);

            Assert.Equal("delete_wall", (string)tool["name"]);
            Assert.Equal("Delete wall", (string)tool["title"]);
            Assert.Equal("Deletes a wall.", (string)tool["description"]);
            Assert.Equal("object", (string)tool["inputSchema"]["type"]);
            Assert.Equal("object", (string)tool["outputSchema"]["type"]);

            var annotations = (JsonObject)tool["annotations"];
            Assert.Equal("Delete wall (annotation)", (string)annotations["title"]);
            Assert.False((bool)annotations["readOnlyHint"]);
            Assert.True((bool)annotations["destructiveHint"]);
            Assert.True((bool)annotations["idempotentHint"]);
            Assert.False((bool)annotations["openWorldHint"]);

            var icon = (JsonObject)tool["icons"][0];
            Assert.Equal("https://example.com/delete.png", (string)icon["src"]);
            Assert.Equal("image/png", (string)icon["mimeType"]);
            Assert.Equal("48x48", (string)icon["sizes"][0]);
            Assert.Equal("light", (string)icon["theme"]);

            Assert.Equal("edit", (string)tool["_meta"]["com.example/category"]);
        }

        [Fact]
        public void Omits_everything_that_is_not_set()
        {
            JsonObject tool = McpToolDefinition.FromDescriptor(Descriptors.Simple("plain"));

            Assert.Null(tool["title"]);
            Assert.Null(tool["outputSchema"]);
            Assert.Null(tool["annotations"]);
            Assert.Null(tool["icons"]);
            Assert.Null(tool["_meta"]);
        }

        [Fact]
        public void Only_set_annotation_hints_are_sent()
        {
            var descriptor = new ToolDescriptor("t", null, "d", new ToolAnnotationsInfo(null, true, null, null, null),
                null, null, Descriptors.ReflectCppFlatSchema, null);

            var annotations = (JsonObject)McpToolDefinition.FromDescriptor(descriptor)["annotations"];

            Assert.Single(annotations);
            Assert.True((bool)annotations["readOnlyHint"]);
        }
    }
}
