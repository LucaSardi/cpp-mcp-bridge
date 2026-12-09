using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Assistant.Contracts;
using Assistant.Mcp;
using Assistant.Mcp.Mock;
using NUnit.Framework;

namespace Assistant.Tests
{
    public class SynchronizerAndServerTests
    {
        private sealed class Setup
        {
            public readonly FakeToolPort Port = new FakeToolPort();
            public readonly MockToolCollection Tools = new MockToolCollection();
            public readonly MockMcpServer Server;
            public readonly NativeToolSynchronizer Sync;
            public readonly List<string> Notifications = new List<string>();

            public Setup()
            {
                Server = new MockMcpServer(Tools, null);
                Server.NotificationSent += n => Notifications.Add(n);
                Sync = new NativeToolSynchronizer(Port, Tools, null);
            }

            public async Task<JsonObject> Request(string json)
            {
                return (JsonObject)JsonNode.Parse(await Server.HandleRequestAsync(json, CancellationToken.None));
            }

            public async Task<string[]> ListedNames()
            {
                var response = await Request("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}");
                return ((JsonArray)response["result"]["tools"]).Select(t => (string)t["name"]).ToArray();
            }
        }

        [Test]
        public async Task Start_registers_all_native_tools_with_one_notification()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("b"), a => Descriptors.Ok("{}"));
            s.Port.Add(Descriptors.Simple("a"), a => Descriptors.Ok("{}"));

            s.Sync.Start();

            Assert.That(await s.ListedNames(), Is.EqualTo(new[] { "a", "b" }));
            Assert.That(s.Notifications, Has.Count.EqualTo(1));
            Assert.That(s.Notifications[0], Does.Contain("notifications/tools/list_changed"));
        }

        [Test]
        public async Task Native_changes_add_replace_and_remove_tools()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("a"), x => Descriptors.Ok("{}"));
            s.Sync.Start();
            s.Notifications.Clear();

            s.Port.Add(Descriptors.Simple("b"), x => Descriptors.Ok("{}"));
            Assert.That(await s.ListedNames(), Is.EqualTo(new[] { "a", "b" }));

            s.Port.Add(Descriptors.Simple("a", null, "Changed description."), x => Descriptors.Ok("{}"));
            var listed = (JsonArray)(await s.Request("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}"))["result"]["tools"];
            Assert.That((string)listed[0]["description"], Is.EqualTo("Changed description."));

            s.Port.Remove("b");
            Assert.That(await s.ListedNames(), Is.EqualTo(new[] { "a" }));

            Assert.That(s.Notifications, Has.Count.EqualTo(3));
        }

        [Test]
        public void Unchanged_tools_do_not_cause_notifications()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("a"), x => Descriptors.Ok("{}"));
            s.Sync.Start();
            s.Notifications.Clear();

            s.Sync.Sync();

            Assert.That(s.Notifications, Is.Empty);
        }

        [Test]
        public async Task A_tool_with_a_broken_schema_is_skipped_others_stay()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("good"), x => Descriptors.Ok("{}"));
            s.Port.Add(new ToolDescriptor("broken", null, "d", null, null, null, "{\"$ref\":\"#/$defs/Missing\",\"$defs\":{}}", null),
                x => Descriptors.Ok("{}"));

            s.Sync.Start();

            Assert.That(await s.ListedNames(), Is.EqualTo(new[] { "good" }));
        }

        [Test]
        public async Task After_dispose_native_changes_are_ignored()
        {
            var s = new Setup();
            s.Sync.Start();
            s.Sync.Dispose();

            s.Port.Add(Descriptors.Simple("late"), x => Descriptors.Ok("{}"));

            Assert.That(await s.ListedNames(), Is.Empty);
        }

        [Test]
        public async Task Tools_call_round_trip_and_protocol_errors()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("echo"), args => Descriptors.Ok(args));
            s.Sync.Start();

            var ok = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"id\":\"ä\"}}}");
            Assert.That((int)ok["id"], Is.EqualTo(7));
            Assert.That((string)ok["result"]["content"][0]["text"], Is.EqualTo("{\"id\":\"ä\"}"));

            var unknown = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":\"nope\"}}");
            Assert.That((int)unknown["error"]["code"], Is.EqualTo(-32602));

            var badArgs = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":[1]}}");
            Assert.That((int)badArgs["error"]["code"], Is.EqualTo(-32602));

            var noMethod = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"prompts/list\"}");
            Assert.That((int)noMethod["error"]["code"], Is.EqualTo(-32601));

            var notJson = await s.Request("not json");
            Assert.That((int)notJson["error"]["code"], Is.EqualTo(-32700));
        }

        [Test]
        public async Task An_exception_in_a_tool_becomes_isError_and_bad_requests_are_rejected()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("throws"), args => { throw new System.InvalidOperationException("bridge down"); });
            s.Sync.Start();

            var result = (await s.Request("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"throws\"}}"))["result"];
            Assert.That((bool)result["isError"], Is.True);
            Assert.That((string)result["content"][0]["text"], Does.Contain("bridge down"));

            var noMethod = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":42}");
            Assert.That((int)noMethod["error"]["code"], Is.EqualTo(-32600));

            var noName = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":5}}");
            Assert.That((int)noName["error"]["code"], Is.EqualTo(-32602));
        }

        [Test]
        public async Task A_tool_that_changes_the_tool_set_during_its_call_is_handled()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("enable"), args =>
            {
                s.Port.Add(Descriptors.Simple("extra"), x => Descriptors.Ok("{}"));
                return Descriptors.Ok("{}");
            });
            s.Sync.Start();
            s.Notifications.Clear();

            await s.Request("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"enable\",\"arguments\":{}}}");

            Assert.That(await s.ListedNames(), Is.EqualTo(new[] { "enable", "extra" }));
            Assert.That(s.Notifications, Has.Count.EqualTo(1));
        }

        [Test]
        public async Task Host_start_and_stop()
        {
            var port = new FakeToolPort();
            port.Add(Descriptors.Simple("a"), x => Descriptors.Ok("{}"));
            var host = new AssistantHost(port, null);

            host.Start();
            Assert.That(host.IsRunning, Is.True);
            var tools = await host.Client.ListToolsAsync();
            Assert.That(tools, Has.Count.EqualTo(1));

            host.Stop();
            Assert.That(host.IsRunning, Is.False);
        }
    }
}
