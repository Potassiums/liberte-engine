#include "Editor/Automation/AutomationServer.h"
#include "Editor/Automation/McpServer.h"
#include "Editor/Program.h"
#include "Editor/SessionFixture.h"

#include <format>
#include <future>
#include <set>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// An editor that listens. The test asks from a second thread while this one answers, as in the program.
struct ServerFixture : SessionFixture
{
	ServerFixture()
	{
		Result<std::unique_ptr<AutomationServer>> started = AutomationServer::Start(*Editor);
		REQUIRE_MESSAGE(started.IsOk(), started.GetError().Describe());
		Server = started.Take();
	}
	template <class Ask>
	auto Answering(Ask ask)
	{
		auto answer = std::async(std::launch::async, ask);
		while (answer.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			Server->Poll(std::chrono::milliseconds(1));
		return answer.get();
	}
	Result<Json> Call(const std::string& method, const Json& arguments = Json::MakeObject())
	{
		return Answering([&] { return RpcClient(Server->Port(), Server->Token()).Call(method, arguments); });
	}
	// What comes back for these very bytes, until the server is silent or ends the connection.
	std::string Send(const std::vector<std::string>& parts)
	{
		return Answering(
			[&]
			{
				Socket socket = Socket::Connect(Server->Port()).Take();
				std::string received;
				bool isThere = true;
				for (const std::string& part : parts)
				{
					std::string_view rest = part;
					isThere = isThere && socket.Send(rest);
					Socket::Wish wish{&socket};
					Socket::Wait({&wish, 1}, std::chrono::milliseconds(&part == &parts.back() ? 1000 : 20));
					isThere = isThere && socket.Receive(received);
				}
				return received;
			});
	}
	std::string Head(std::string_view more = "", size_t length = s_Question.size()) const
	{
		return std::format("POST /rpc HTTP/1.1\r\nHost: 127.0.0.1:{}\r\nAuthorization: Bearer {}\r\n{}Content-Length: "
						   "{}\r\n\r\n",
			Server->Port(), Server->Token(), more, length);
	}

	static constexpr std::string_view s_Question = R"({"jsonrpc":"2.0","id":7,"method":"Play.Read"})";
	static constexpr std::string_view s_Answer = R"({"jsonrpc":"2.0","id":7,"result":{"State":"Stopped"}})";
	std::unique_ptr<AutomationServer> Server;
};

std::string AnswerTo(Session& session, std::string_view message)
{
	return AnswerJsonRpc(session, message);
}

} // namespace

TEST_SUITE_BEGIN("Automation");

TEST_CASE("HTTP messages are taken off as soon as all of one is there")
{
	std::string received;
	const std::string two = "POST /rpc HTTP/1.1\r\nHost: a\r\ncontent-length:  5 \r\n\r\nhelloGET / HTTP/1.1\r\n\r\n";
	for (size_t i = 0; i < two.size(); i++)
	{
		received += two[i];
		const Result<std::optional<HttpMessage>> message = TakeHttpMessage(received);
		REQUIRE(message.IsOk());
		const bool isFirst = i + 1 == two.find("GET"), isSecond = i + 1 == two.size();
		REQUIRE_EQ(message->has_value(), isFirst || isSecond);
		if (isFirst)
		{
			CHECK_EQ((*message)->StartLine, "POST /rpc HTTP/1.1");
			CHECK_EQ(*(*message)->FindHeader("Content-Length"), "5");
			CHECK_EQ((*message)->FindHeader("Content"), nullptr);
			CHECK_EQ((*message)->Body, "hello");
		}
		if (isSecond)
			CHECK_EQ((*message)->StartLine, "GET / HTTP/1.1");
	}
	CHECK(received.empty());
}

TEST_CASE("HTTP that is not understood is refused, not guessed at")
{
	const auto failureOf = [](std::string received)
	{
		const Result<std::optional<HttpMessage>> message = TakeHttpMessage(received);
		return message ? "" : message.GetError().Message;
	};
	CHECK_EQ(
		failureOf("GET / HTTP/1.1\r\nHost\r\n\r\n"), "'Host' is no header: it has to be a name, a colon and a value");
	CHECK(
		failureOf("GET / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n").find("Content-Length") != std::string::npos);
	for (const char* length : {"-1", "5x", "", "99999999999999999999999", "999999999999"})
		CHECK(failureOf(std::format("GET / HTTP/1.1\r\nContent-Length: {}\r\n\r\n", length))
				.starts_with("Content-Length"));
	CHECK_EQ(failureOf(std::string(20000, 'a')), "the head of a message is longer than 16384 bytes");
}

TEST_CASE_FIXTURE(ServerFixture, "The editor answers on a connection that stays open")
{
	const std::string question(s_Question);
	const std::string answer = Send({Head() + question});
	CHECK(answer.starts_with("HTTP/1.1 200 OK\r\n"));
	CHECK(answer.ends_with("\r\n\r\n" + std::string(s_Answer)));
	// Two at once, and one in three pieces.
	const std::string all = Send({Head() + question + Head(), question.substr(0, 9), question.substr(9)});
	CHECK_NE(all.find(s_Answer), all.rfind(s_Answer));
	CHECK(Send({Head("Connection: close\r\n") + question}).find("Connection: close") != std::string::npos);
	// A notification has no answer.
	const std::string_view notification = R"({"jsonrpc":"2.0","method":"Entity.Create"})";
	CHECK(Send({Head("", notification.size()) + std::string(notification)}).starts_with("HTTP/1.1 204 "));
	CHECK_EQ(Tree(), "Entity");
}

TEST_CASE_FIXTURE(ServerFixture, "Who has no token, and any page of a browser, is refused")
{
	const std::string create = R"({"jsonrpc":"2.0","id":1,"method":"Entity.Create"})";
	const auto statusOf = [&](std::string_view path, std::string_view host, std::string_view token,
							  std::string_view more = "", std::string_view method = "POST")
	{
		const std::string answer =
			Send({std::format("{} {} HTTP/1.1\r\nHost: {}\r\n{}{}Content-Length: {}\r\n\r\n{}", method, path, host,
				token.empty() ? "" : std::format("Authorization: Bearer {}\r\n", token), more, create.size(), create)});
		CHECK(answer.find("result") == std::string::npos);
		return answer.substr(9, 3);
	};
	const std::string host = std::format("127.0.0.1:{}", Server->Port());
	std::string wrong = Server->Token();
	wrong.back() = wrong.back() == '0' ? '1' : '0';
	CHECK_EQ(statusOf("/rpc", host, ""), "401");
	CHECK_EQ(statusOf("/rpc", host, wrong), "401");
	CHECK_EQ(statusOf("/rpc", host, Server->Token() + "0"), "401");
	CHECK_EQ(statusOf("/rpc", host, Server->Token(), "Origin: http://example.com\r\n"), "403");
	CHECK_EQ(statusOf("/rpc", std::format("example.com:{}", Server->Port()), Server->Token()), "403");
	CHECK_EQ(statusOf("/", host, Server->Token()), "404");
	CHECK_EQ(statusOf("/rpc", host, Server->Token(), "", "GET"), "405");
	CHECK(Send({"no http at all\r\n\r\n\r\n"}).starts_with("HTTP/1.1 403"));
	CHECK(Send({"GET / HTTP/1.1\r\nwrong\r\n\r\n"}).starts_with("HTTP/1.1 400"));
	CHECK_EQ(Editor->Scene().Count(), 0);

	// Every start has a token of its own.
	const Result<std::unique_ptr<AutomationServer>> other = AutomationServer::Start(*Editor);
	REQUIRE(other.IsOk());
	CHECK_NE((*other)->Token(), Server->Token());
	CHECK_EQ(Server->Token().size(), 32);
	// And a port that is taken is not shared.
	CHECK_FALSE(AutomationServer::Start(*Editor, Server->Port()).IsOk());
}

TEST_CASE_FIXTURE(ServerFixture, "Large messages pass whole, and many can ask one after the other")
{
	const std::string name(3'000'000, 'x');
	const Result<Json> made = Call("Entity.Create", Json::MakeObject({{"Name", name}}));
	REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
	const Result<Json> found = Call("Entity.Find");
	REQUIRE(found.IsOk());
	CHECK(found->Find("Entities")->AsArray()[0].Find("Name")->AsString() == name);
	for (int i = 0; i < 100; i++) // More than are kept open at a time.
		REQUIRE(Call("Play.Read").IsOk());
}

TEST_CASE_FIXTURE(SessionFixture, "JSON-RPC errors say of which kind they are")
{
	const auto check = [&](std::string_view message, std::string_view answer)
	{ CHECK_EQ(AnswerTo(*Editor, message).substr(0, answer.size()), answer); };
	check("{", R"({"jsonrpc":"2.0","id":null,"error":{"code":-32700,"message":")");
	check("[]", R"({"jsonrpc":"2.0","id":null,"error":{"code":-32600,"message":"a request has to be)");
	check("3", R"({"jsonrpc":"2.0","id":null,"error":{"code":-32600,)");
	check(R"({"jsonrpc":"1.0","id":1,"method":"Play.Read"})", R"({"jsonrpc":"2.0","id":1,"error":{"code":-32600,)");
	check(R"({"jsonrpc":"2.0","id":"a","method":"Entity.Creat"})",
		R"({"jsonrpc":"2.0","id":"a","error":{"code":-32601,"message":"unknown command 'Entity.Creat'. Did you mean )"
		R"('Entity.Create'?)");
	check(R"({"jsonrpc":"2.0","id":2,"method":"Play.Read","params":[1]})",
		R"({"jsonrpc":"2.0","id":2,"error":{"code":-32602,"message":"Play.Read has to be an empty object, not a list)");
	check(R"({"jsonrpc":"2.0","id":2,"method":"Entity.Create","params":{"Index":-5}})",
		R"({"jsonrpc":"2.0","id":2,"error":{"code":-32602,"message":"Entity.Create.Index has to be a whole number of )"
		R"(at least -1, not the number -5")");
	check(R"({"jsonrpc":"2.0","id":3,"method":"Edit.Undo"})",
		R"({"jsonrpc":"2.0","id":3,"error":{"code":1,"message":"there is nothing to undo","data":{"Message":"there is )"
		R"(nothing to undo"}}})");
	// Several at once, one of them without an id and so without an answer.
	CHECK_EQ(AnswerTo(*Editor,
				 R"([{"jsonrpc":"2.0","method":"Entity.Create"},)"
				 R"({"jsonrpc":"2.0","id":1,"method":"Edit.Undo"},{"jsonrpc":"2.0","id":2,"method":"Play.Read"}])"),
		R"([{"jsonrpc":"2.0","id":1,"result":{"Label":"Create entity"}},)"
		R"({"jsonrpc":"2.0","id":2,"result":{"State":"Stopped"}}])");
}

TEST_CASE_FIXTURE(ServerFixture, "Everything the editor can do can be done through automation")
{
	// Asked through the connection, as a program from outside does it.
	const Result<Json> listed = Call("Editor.Commands");
	REQUIRE_MESSAGE(listed.IsOk(), listed.GetError().Describe());
	std::set<std::string> methods;
	for (const Json& command : listed->Find("Commands")->AsArray())
	{
		methods.insert(command.Find("Id")->AsString());
		CHECK_EQ(command.Find("Arguments")->Find("type")->AsString(), "object");
	}
	McpServer mcp(
		[&](std::string_view command, const Json& arguments) { return Call(std::string(command), arguments); });
	const Result<Json> tools = ReadJson(mcp.Answer(R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})"));
	std::set<std::string> toolNames;
	for (const Json& tool : tools->Find("result")->Find("tools")->AsArray())
		toolNames.insert(tool.Find("name")->AsString());

	for (const auto& command : Editor->Commands().All())
	{
		INFO(command->Id);
		CHECK(methods.contains(command->Id));
		// It is there to be called, not only listed: it has to find fault with the arguments.
		const Result<Json> answer = Call(command->Id, Json::MakeObject({{"NoSuchArgument", 1}}));
		REQUIRE_FALSE(answer.IsOk());
		CHECK_MESSAGE(answer.GetError().Message.starts_with(command->Id + " has no field 'NoSuchArgument'"),
			answer.GetError().Message);
		std::string tool = command->Id;
		std::ranges::replace(tool, '.', '_');
		CHECK(toolNames.contains(tool));
		CHECK(tool.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") ==
			  std::string::npos);
	}
	CHECK_EQ(methods.size(), Editor->Commands().All().size());
	CHECK_EQ(toolNames.size(), methods.size()); // No two commands share a tool.
}

namespace
{

struct McpFixture : SessionFixture
{
	explicit McpFixture(std::vector<System> systems = {MakeMover()})
		: SessionFixture(std::move(systems))
	{
	}
	Json Ask(const std::string& method, const std::string& parameters = "{}")
	{
		return *ReadJson(
			Mcp.Answer(R"({"jsonrpc":"2.0","id":1,"method":")" + method + R"(","params":)" + parameters + "}"));
	}
	static std::string Modern(std::string_view more = "", std::string_view version = "2026-07-28")
	{
		return std::format(R"({{"_meta":{{"io.modelcontextprotocol/protocolVersion":"{}",)"
						   R"("io.modelcontextprotocol/clientCapabilities":{{}}}}{}}})",
			version, more);
	}

	McpServer Mcp{[this](std::string_view command, const Json& arguments) { return Editor->Run(command, arguments); }};
};

} // namespace

TEST_CASE_FIXTURE(McpFixture, "MCP with a handshake")
{
	const auto versionFor = [&](std::string_view wanted)
	{
		const Json answer = Ask("initialize", std::format(R"({{"protocolVersion":"{}","capabilities":{{}}}})", wanted));
		CHECK_EQ(answer.Find("result")->Find("serverInfo")->Find("name")->AsString(), "liberte-engine");
		CHECK_EQ(answer.Find("result")->Find("resultType"), nullptr);
		return answer.Find("result")->Find("protocolVersion")->AsString();
	};
	CHECK_EQ(versionFor("2024-11-05"), "2024-11-05");
	CHECK_EQ(versionFor("2025-11-25"), "2025-11-25");
	CHECK_EQ(versionFor("2023-01-01"), "2025-11-25");
	CHECK_EQ(Mcp.Answer(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"), "");
	CHECK_EQ(WriteJson(Ask("ping"), JsonStyle::Compact), R"({"jsonrpc":"2.0","id":1,"result":{}})");
	CHECK_EQ(Ask("tools/list").Find("result")->Find("ttlMs"), nullptr);

	const Json made = Ask("tools/call", R"({"name":"Entity_Create","arguments":{"Name":"Tree"}})");
	CHECK_FALSE(made.Find("result")->Find("isError")->AsBool());
	CHECK_EQ(Tree(), "Tree");
	Ask("tools/call", R"({"name":"Edit_Undo"})");
	CHECK_EQ(Tree(), "");
}

TEST_CASE_FIXTURE(McpFixture, "MCP without a handshake")
{
	const Json about = Ask("server/discover", Modern());
	CHECK_EQ(about.Find("result")->Find("supportedVersions")->AsArray()[0].AsString(), "2026-07-28");
	CHECK_EQ(about.Find("result")->Find("resultType")->AsString(), "complete");
	const Json tools = Ask("tools/list", Modern());
	CHECK_EQ(tools.Find("result")->Find("ttlMs")->AsInteger(), 0);
	CHECK_EQ(tools.Find("result")->Find("_meta")->Find("io.modelcontextprotocol/serverInfo")->Find("name")->AsString(),
		"liberte-engine");
	const Json made = Ask("tools/call", Modern(R"(,"name":"Entity_Create","arguments":{"Name":"Tree"})"));
	CHECK_EQ(made.Find("result")->Find("resultType")->AsString(), "complete");
	CHECK_EQ(Tree(), "Tree");

	const Json refused = Ask("tools/list", Modern("", "2030-01-01"));
	CHECK_EQ(refused.Find("error")->Find("code")->AsInteger(), -32022);
	CHECK_EQ(refused.Find("error")->Find("data")->Find("requested")->AsString(), "2030-01-01");
	CHECK_EQ(refused.Find("error")->Find("data")->Find("supported")->AsArray()[0].AsString(), "2026-07-28");
	CHECK_EQ(Ask("server/discover").Find("error")->Find("code")->AsInteger(), -32602);
	CHECK_EQ(Ask("tools/list", R"({"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28"}})")
				 .Find("error")
				 ->Find("code")
				 ->AsInteger(),
		-32602);
}

TEST_CASE_FIXTURE(McpFixture, "An agent gets to read what was wrong")
{
	const Json refused = Ask("tools/call", R"({"name":"Entity_Create","arguments":{"Nmae":"Tree"}})");
	const Json& result = *refused.Find("result");
	CHECK(result.Find("isError")->AsBool());
	CHECK(result.Find("content")->AsArray()[0].Find("text")->AsString().starts_with(
		"Entity.Create has no field 'Nmae'. Did you mean 'Name'?"));
	CHECK_EQ(Ask("tools/call", R"({"name":"Entity_Paint"})").Find("error")->Find("message")->AsString(),
		"Unknown tool: Entity_Paint");
	CHECK_EQ(Ask("tools/call").Find("error")->Find("code")->AsInteger(), -32602);
	CHECK_EQ(Ask("resources/list").Find("error")->Find("code")->AsInteger(), -32601);
	CHECK_EQ(Mcp.Answer("{").substr(0, 45), R"({"jsonrpc":"2.0","error":{"code":-32700,"mess)");
	CHECK_EQ(Mcp.Answer("[1]").substr(0, 45), R"({"jsonrpc":"2.0","error":{"code":-32600,"mess)");
	CHECK_EQ(Mcp.Answer(R"({"id":null,"method":"ping"})").substr(0, 40), R"({"jsonrpc":"2.0","error":{"code":-32600,)");
	CHECK_FALSE(Mcp.IsOver());
	Ask("tools/call", R"({"name":"Editor_Quit","arguments":{}})");
	CHECK(Mcp.IsOver());
}

namespace
{

struct WorkshopFixture : McpFixture // Where games have physics.
{
	WorkshopFixture()
		: McpFixture(MakeEngineSystems())
	{
	}
};

} // namespace

TEST_CASE_FIXTURE(
	WorkshopFixture, "An agent builds a door, a chain, a bridge, a lift and a car, and plays them step by step")
{
	const auto call = [&](const std::string& tool, const std::string& arguments = "{}")
	{
		const Json answer = Ask("tools/call", R"({"name":")" + tool + R"(","arguments":)" + arguments + "}");
		const Json* result = answer.Find("result");
		REQUIRE(result);
		const std::string& text = result->Find("content")->AsArray()[0].Find("text")->AsString();
		REQUIRE_MESSAGE(!(result->Find("isError") && result->Find("isError")->AsBool()), text);
		return *ReadJson(text);
	};
	// $1 and $2 are ids of what was made before.
	const auto make = [&](const std::string& name, std::string components, const std::vector<std::string>& ids = {},
						  const std::string& parent = "")
	{
		for (size_t i = 0; i < ids.size(); i++)
		{
			const std::string mark = "$" + std::to_string(i + 1);
			for (size_t at = components.find(mark); at != std::string::npos; at = components.find(mark))
				components.replace(at, mark.size(), '"' + ids[i] + '"');
		}
		const Json made = call("Entity_Create", R"({"Name":")" + name + R"(",)" +
													(parent.empty() ? "" : R"("Parent":")" + parent + R"(",)") +
													R"("Components":)" + components + "}");
		return made.Find("Entity")->AsString();
	};
	const auto read = [&](const std::string& id) { return call("Physics_Read", R"({"Entity":")" + id + R"("})"); };
	const auto placeOf = [&](const std::string& id)
	{
		const Json answer = call("Entity_Read", R"({"Entities":[")" + id + R"("]})");
		const auto& place =
			answer.Find("Entities")->AsArray()[0].Find("Components")->Find("Transform")->Find("Position")->AsArray();
		return vec3(place[0].AsReal(), place[1].AsReal(), place[2].AsReal());
	};
	const auto travelOf = [&](const std::string& id) { return read(id).Find("Joint")->Find("Travel")->AsReal(); };

	make("Ground", R"({"Transform":{"Position":[0,-0.5,0]},"Collider":{"Size":[200,1,200],"Friction":1}})");

	const std::string frame = make("Frame", R"({"Transform":{"Position":[-0.6,1,0]},"Collider":{"Size":[0.2,2,0.2]}})");
	const std::string door = make("Door", R"({"Transform":{"Position":[0,1.02,0]},"Collider":{"Size":[1,2,0.05]},
		"Body":{"Mass":20},"Joint":{"Kind":"Hinge","Other":$1,"Position":[-0.5,0,0],"HasLimits":true,"Least":-90,
		"Most":90}})",
		{frame});
	make("Ball", R"({"Transform":{"Position":[0.3,1,3]},"Collider":{"Shape":"Sphere","Radius":0.2},
		"Body":{"Mass":10,"Velocity":[0,0,-12],"GravityScale":0}})");

	std::string link;
	std::vector<std::string> links;
	for (int i = 0; i < 5; i++)
		links.push_back(link = make("Link",
							std::format(R"({{"Transform":{{"Position":[10,{},0]}},
			"Collider":{{"Shape":"Capsule","Radius":0.05,"Height":0.3}},"Body":{{"AngularDamping":0.5}},
			"Joint":{{"Kind":"Ball","Position":[0,0.15,0]{}}}}})",
								5 - 0.3 * i, i ? R"(,"Other":$1)" : ""),
							{link}));

	const std::string shore = make("Shore", R"({"Transform":{"Position":[19,3,0]},"Collider":{"Size":[1,0.2,2]}})");
	const std::string far =
		make("Far shore", R"({"Transform":{"Position":[23.759,3,0]},"Collider":{"Size":[1,0.2,2]}})");
	std::vector<std::string> planks;
	for (int i = 0; i < 4; i++) // They hang through: two go down, two go up.
		planks.push_back(make("Plank",
			std::format(R"({{"Transform":{{"Position":[{},{},0],"Rotation":[0,0,{}]}},
			"Collider":{{"Size":[0.94,0.1,2]}},"Body":{{"Mass":5,"AngularDamping":1}},
			"Joint":{{"Other":$1,"Position":[-0.5,0,0],"Axis":[0,0,1],"BreakForce":3000}}}})",
				19.97 + 0.9397 * i, i % 3 ? 2.487 : 2.829, i < 2 ? -20 : 20),
			{i ? planks.back() : shore}));
	// It is held at its other end too, by an entity below it.
	make("End", R"({"Transform":{"Position":[0.5,0,0]},"Joint":{"Other":$1,"Axis":[0,0,1],"BreakForce":3000}})", {far},
		planks.back());
	const std::string anvil = make("Anvil", R"({"Transform":{"Position":[21.38,6,0]},"Collider":{"Size":[0.8,0.8,0.8]},
		"Body":{"Mass":900}})");

	const std::string lift = make("Lift", R"({"Transform":{"Position":[30,0.1,0]},"Collider":{"Size":[2,0.2,2]},
		"Body":{"Mass":100},"Joint":{"Kind":"Slider","HasLimits":true,"Most":4,"Motor":"Target","Target":3,"Speed":2,
		"Strength":3000}})");

	const std::string car = make("Car", R"({"Transform":{"Position":[50,0.8,0]},"Collider":{"Size":[1.4,0.5,3.4]},
		"Body":{"Mass":600}})");
	for (const auto& [x, z] : {std::pair(-0.95, -1.2), {0.95, -1.2}, {-0.95, 1.2}, {0.95, 1.2}})
		make("Wheel",
			std::format(R"({{"Transform":{{"Position":[{},0.4,{}]}},
			"Collider":{{"Shape":"Sphere","Radius":0.4,"Friction":1.5}},"Body":{{"Mass":20}},
			"Joint":{{"Other":$1,"Axis":[1,0,0],"Motor":"Speed","Speed":-400,"Strength":200}}}})",
				50 + x, z),
			{car});

	const std::string before = Text();
	const auto play = [&]
	{
		call("Play_Start", R"({"Paused":true})");
		CHECK_EQ(call("Physics_Read").Find("Joints")->AsInteger(), 16);
		std::string log;
		for (int i = 0; i < 24; i++)
		{
			call("Play_Step", R"({"Frames":10})");
			if (i == 3) // The anvil is still on its way.
				CHECK_EQ(call("Physics_Read").Find("Joints")->AsInteger(), 16);
			for (const std::string& id : {door, links.back(), anvil, lift, car})
				log += WriteJson(read(id), JsonStyle::Compact);
		}
		return log;
	};
	const std::string first = play();
	CHECK_LT(std::abs(travelOf(door)), 93);
	CHECK_GT(std::abs(travelOf(door)), 60); // The ball has opened it.
	const Json hinge = *read(door).Find("Joint");
	CHECK_EQ(hinge.Find("Holds")->Find("Entity")->AsString(), door);
	CHECK_EQ(hinge.Find("To")->Find("Name")->AsString(), "Frame");
	CHECK_FALSE(hinge.Find("IsBroken")->AsBool());
	CHECK_LT(glm::distance(placeOf(links.back()), vec3(10, 3.8f, 0)), 0.02f);
	CHECK_EQ(read(links[0]).Find("Joint")->Find("To")->AsString(), "the world");
	CHECK_LT(placeOf(anvil).y, 1); // Through the bridge, onto the ground.
	CHECK_LT(call("Physics_Read").Find("Joints")->AsInteger(), 16);
	CHECK_EQ(placeOf(lift).y, doctest::Approx(3.1).epsilon(0.01));
	CHECK_LT(placeOf(car).z, -6);
	CHECK_LT(std::abs(placeOf(car).x - 50), 0.5);
	call("Play_Stop");
	CHECK_EQ(Text(), before);
	CHECK_EQ(play(), first);
	call("Play_Stop");

	// Whoever joins what cannot be joined gets to read why.
	const std::string loose = make("Loose", R"({"Joint":{}})");
	CHECK_NE(read(loose).Find("Joint")->Find("Problem"), nullptr);
}

TEST_CASE("The program's options")
{
	const auto failureOf = [](const std::vector<std::string>& arguments)
	{
		const Result<ProgramOptions> options = ReadOptions(arguments);
		return options ? "" : options.GetError().Message;
	};
	const Result<ProgramOptions> options =
		ReadOptions({"--headless", "--project", "A B", "--plugins", "C", "--port", "80", "--plugins", "D"});
	REQUIRE(options.IsOk());
	CHECK(options->Mode == ProgramMode::Headless);
	CHECK_EQ(options->Project, "A B");
	CHECK_EQ(options->Port, 80);
	CHECK_EQ(options->Plugins, std::vector<std::string>{"C", "D"});
	CHECK(ReadOptions({"--mcp", "--headless"})->Mode == ProgramMode::Mcp);
	CHECK(ReadOptions({"--mcp", "--attach"})->Mode == ProgramMode::Attach);
	CHECK(ReadOptions({"--mcp", "--version"})->Mode == ProgramMode::Version);
	CHECK(ReadOptions({"--help"})->Mode == ProgramMode::Help);
	CHECK(ReadOptions({})->Mode == ProgramMode::Window);
	CHECK_FALSE(ReadOptions({"--project", "A"})->IsHidden);
	CHECK(ReadOptions({"--project", "A", "--hidden"})->IsHidden);
	CHECK_FALSE(failureOf({"--mcp", "--hidden"}).empty());
	CHECK_EQ(failureOf({"--headles"}), "unknown option '--headles'. --help lists those there are");
	CHECK_EQ(failureOf({"--port"}), "--port needs a value after it");
	CHECK_EQ(failureOf({"--port", "65536"}), "--port has to be a number from 0 to 65535, not '65536'");
	CHECK_EQ(failureOf({"--attach"}), "--attach goes with --mcp only");
	CHECK_FALSE(failureOf({"--attach", "--mcp", "--port", "80"}).empty());
	CHECK_FALSE(ReadOptions({"--mcp"})->PlaysSound);
	CHECK(ReadOptions({"--mcp", "--sound"})->PlaysSound);
	CHECK_FALSE(failureOf({"--attach", "--mcp", "--sound"}).empty()); // The other one has decided that already.
}

TEST_SUITE_END();
