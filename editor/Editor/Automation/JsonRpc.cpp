#include "Editor/Automation/JsonRpc.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"

#include <format>

namespace Engine::Editor
{

Json MakeRpcAnswer(const Json& id, Json result)
{
	return Json::MakeObject({{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}});
}

Json MakeRpcError(const Json& id, int code, std::string_view message, Json data)
{
	Json error = Json::MakeObject({{"code", code}, {"message", message}});
	if (!data.IsNull())
		error.Set("data", std::move(data));
	return Json::MakeObject({{"jsonrpc", "2.0"}, {"id", id}, {"error", std::move(error)}});
}

namespace
{

Json AnswerCall(Session& session, const Json& id, const std::string& method, const Json& arguments)
{
	const Command* command = session.Commands().Find(method);
	if (!command)
		return MakeRpcError(id, RpcCode::UnknownMethod, session.Commands().DescribeUnknown(method));
	const Result<AnyValue> values = Session::ReadArguments(*command, arguments);
	if (!values)
		return MakeRpcError(id, RpcCode::WrongArguments, values.GetError().Message, ToAnswer(values.GetError()));
	Result<Json> result = session.Run(*command, *values);
	if (!result)
		return MakeRpcError(id, RpcCode::Failed, result.GetError().Describe(), ToAnswer(result.GetError()));
	return MakeRpcAnswer(id, result.Take());
}

// Null: it was a notification.
Json AnswerOne(Session& session, const Json& request)
{
	const Json* version = request.Find("jsonrpc");
	const Json* method = request.Find("method");
	const Json* id = request.Find("id");
	const Json* arguments = request.Find("params");
	if (!version || *version != Json("2.0") || !method || !method->IsString())
		return MakeRpcError(id ? *id : Json(), RpcCode::NoRequest,
			std::format("a request has to be an object with \"jsonrpc\": \"2.0\" and the name of a method, not {}",
				request.DescribeValue()));
	Json answer =
		AnswerCall(session, id ? *id : Json(), method->AsString(), arguments ? *arguments : Json::MakeObject());
	return id ? std::move(answer) : Json();
}

} // namespace

std::string AnswerJsonRpc(Session& session, std::string_view message)
{
	const Result<Json> request = ReadJson(message);
	if (!request)
		return WriteJson(MakeRpcError(nullptr, RpcCode::NoJson, request.GetError().Message,
							 Json::MakeObject({
								 {"Line", request.GetError().Line},
								 {"Column", request.GetError().Column},
							 })),
			JsonStyle::Compact);
	Json answer;
	if (request->IsArray() && !request->AsArray().empty())
	{
		Json answers = Json::MakeArray();
		for (const Json& one : request->AsArray())
			if (Json answerToOne = AnswerOne(session, one); !answerToOne.IsNull())
				answers.Append(std::move(answerToOne));
		if (!answers.AsArray().empty())
			answer = std::move(answers);
	}
	else
		answer = AnswerOne(session, *request);
	return answer.IsNull() ? "" : WriteJson(answer, JsonStyle::Compact);
}

Result<Json> RpcClient::Call(std::string_view method, const Json& arguments)
{
	const Json request =
		Json::MakeObject({{"jsonrpc", "2.0"}, {"id", ++m_LastId}, {"method", method}, {"params", arguments}});
	const Result<HttpResponse> response = m_Http.Post("/rpc", m_Token, WriteJson(request, JsonStyle::Compact));
	if (!response)
		return response.GetError();
	Result<Json> answer = ReadJson(response->Body);
	if (response->Status != 200 || !answer)
		return Error{std::format("the editor answered with status {}: {}", response->Status, response->Body)};
	if (Json* result = answer->Find("result"))
		return std::move(*result);
	const Json* error = answer->Find("error");
	const Json* text = error ? error->Find("message") : nullptr;
	return Error{text && text->IsString() ? text->AsString() : "the editor's answer makes no sense: " + response->Body};
}

} // namespace Engine::Editor
