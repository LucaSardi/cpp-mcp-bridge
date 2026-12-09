using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Assistant.Contracts;
using Assistant.Mcp;
using Assistant.Mcp.Mock;
using Xunit;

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

            public JsonObject Request(string json)
            {
                return (JsonObject)JsonNode.Parse(Server.HandleRequestAsync(json, CancellationToken.None).GetAwaiter().GetResult());
            }

            public string[] ListedNames()
            {
                var response = Request("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}");
                return ((JsonArray)response["result"]["tools"]).Select(t => (string)t["name"]).ToArray();
            }
        }

        [Fact]
        public void Start_registers_all_native_tools_with_one_notification()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("b"), a => Descriptors.Ok("{}"));
            s.Port.Add(Descriptors.Simple("a"), a => Descriptors.Ok("{}"));

            s.Sync.Start();

            Assert.Equal(new[] { "a", "b" }, s.ListedNames());
            Assert.Single(s.Notifications);
            Assert.Contains("notifications/tools/list_changed", s.Notifications[0]);
        }

        [Fact]
        public void Native_changes_add_replace_and_remove_tools()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("a"), x => Descriptors.Ok("{}"));
            s.Sync.Start();
            s.Notifications.Clear();

            s.Port.Add(Descriptors.Simple("b"), x => Descriptors.Ok("{}"));
            Assert.Equal(new[] { "a", "b" }, s.ListedNames());

            s.Port.Add(Descriptors.Simple("a", null, "Changed description."), x => Descriptors.Ok("{}"));
            var listed = (JsonArray)s.Request("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}")["result"]["tools"];
            Assert.Equal("Changed description.", (string)listed[0]["description"]);

            s.Port.Remove("b");
            Assert.Equal(new[] { "a" }, s.ListedNames());

            Assert.Equal(3, s.Notifications.Count);
        }

        [Fact]
        public void Unchanged_tools_do_not_cause_notifications()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("a"), x => Descriptors.Ok("{}"));
            s.Sync.Start();
            s.Notifications.Clear();

            s.Sync.Sync();

            Assert.Empty(s.Notifications);
        }

        [Fact]
        public void A_tool_with_a_broken_schema_is_skipped_others_stay()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("good"), x => Descriptors.Ok("{}"));
            s.Port.Add(new ToolDescriptor("broken", null, "d", null, null, null, "{\"$ref\":\"#/$defs/Missing\",\"$defs\":{}}", null),
                x => Descriptors.Ok("{}"));

            s.Sync.Start();

            Assert.Equal(new[] { "good" }, s.ListedNames());
        }

        [Fact]
        public void After_dispose_native_changes_are_ignored()
        {
            var s = new Setup();
            s.Sync.Start();
            s.Sync.Dispose();

            s.Port.Add(Descriptors.Simple("late"), x => Descriptors.Ok("{}"));

            Assert.Empty(s.ListedNames());
        }

        [Fact]
        public void Tools_call_round_trip_and_protocol_errors()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("echo"), args => Descriptors.Ok(args));
            s.Sync.Start();

            var ok = s.Request("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"id\":\"ä\"}}}");
            Assert.Equal(7, (int)ok["id"]);
            Assert.Equal("{\"id\":\"ä\"}", (string)ok["result"]["content"][0]["text"]);

            var unknown = s.Request("{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":\"nope\"}}");
            Assert.Equal(-32602, (int)unknown["error"]["code"]);

            var badArgs = s.Request("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":[1]}}");
            Assert.Equal(-32602, (int)badArgs["error"]["code"]);

            var noMethod = s.Request("{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"prompts/list\"}");
            Assert.Equal(-32601, (int)noMethod["error"]["code"]);

            var notJson = s.Request("not json");
            Assert.Equal(-32700, (int)notJson["error"]["code"]);
        }

        [Fact]
        public void An_exception_in_a_tool_becomes_isError_and_bad_requests_are_rejected()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("throws"), args => { throw new System.InvalidOperationException("bridge down"); });
            s.Sync.Start();

            var result = s.Request("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"throws\"}}")["result"];
            Assert.True((bool)result["isError"]);
            Assert.Contains("bridge down", (string)result["content"][0]["text"]);

            var noMethod = s.Request("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":42}");
            Assert.Equal(-32600, (int)noMethod["error"]["code"]);

            var noName = s.Request("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":5}}");
            Assert.Equal(-32602, (int)noName["error"]["code"]);
        }

        [Fact]
        public void A_tool_that_changes_the_tool_set_during_its_call_is_handled()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("enable"), args =>
            {
                s.Port.Add(Descriptors.Simple("extra"), x => Descriptors.Ok("{}"));
                return Descriptors.Ok("{}");
            });
            s.Sync.Start();
            s.Notifications.Clear();

            s.Request("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"enable\",\"arguments\":{}}}");

            Assert.Equal(new[] { "enable", "extra" }, s.ListedNames());
            Assert.Single(s.Notifications);
        }

        [Fact]
        public async Task Host_start_and_stop()
        {
            var port = new FakeToolPort();
            port.Add(Descriptors.Simple("a"), x => Descriptors.Ok("{}"));
            var host = new AssistantHost(port, null);

            host.Start();
            Assert.True(host.IsRunning);
            var tools = await host.Client.ListToolsAsync();
            Assert.Single(tools);

            host.Stop();
            Assert.False(host.IsRunning);
        }
    }
}
