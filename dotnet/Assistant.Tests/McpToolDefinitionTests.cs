using System.Text.Json.Nodes;
using Assistant.Contracts;
using Assistant.Mcp;
using NUnit.Framework;

namespace Assistant.Tests
{
    public class McpToolDefinitionTests
    {
        [Test]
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

            Assert.That((string)tool["name"], Is.EqualTo("delete_wall"));
            Assert.That((string)tool["title"], Is.EqualTo("Delete wall"));
            Assert.That((string)tool["description"], Is.EqualTo("Deletes a wall."));
            Assert.That((string)tool["inputSchema"]["type"], Is.EqualTo("object"));
            Assert.That((string)tool["outputSchema"]["type"], Is.EqualTo("object"));

            var annotations = (JsonObject)tool["annotations"];
            Assert.That((string)annotations["title"], Is.EqualTo("Delete wall (annotation)"));
            Assert.That((bool)annotations["readOnlyHint"], Is.False);
            Assert.That((bool)annotations["destructiveHint"], Is.True);
            Assert.That((bool)annotations["idempotentHint"], Is.True);
            Assert.That((bool)annotations["openWorldHint"], Is.False);

            var icon = (JsonObject)tool["icons"][0];
            Assert.That((string)icon["src"], Is.EqualTo("https://example.com/delete.png"));
            Assert.That((string)icon["mimeType"], Is.EqualTo("image/png"));
            Assert.That((string)icon["sizes"][0], Is.EqualTo("48x48"));
            Assert.That((string)icon["theme"], Is.EqualTo("light"));

            Assert.That((string)tool["_meta"]["com.example/category"], Is.EqualTo("edit"));
        }

        [Test]
        public void Omits_everything_that_is_not_set()
        {
            JsonObject tool = McpToolDefinition.FromDescriptor(Descriptors.Simple("plain"));

            Assert.That(tool["title"], Is.Null);
            Assert.That(tool["outputSchema"], Is.Null);
            Assert.That(tool["annotations"], Is.Null);
            Assert.That(tool["icons"], Is.Null);
            Assert.That(tool["_meta"], Is.Null);
        }

        [Test]
        public void Only_set_annotation_hints_are_sent()
        {
            var descriptor = new ToolDescriptor("t", null, "d", new ToolAnnotationsInfo(null, true, null, null, null),
                null, null, Descriptors.ReflectCppFlatSchema, null);

            var annotations = (JsonObject)McpToolDefinition.FromDescriptor(descriptor)["annotations"];

            Assert.That(annotations, Has.Count.EqualTo(1));
            Assert.That((bool)annotations["readOnlyHint"], Is.True);
        }
    }
}
