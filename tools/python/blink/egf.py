"""The egf protocol of egfMan2 on a `blink.Client` (no bpy).

egfMan2 is a BLINK server (`app` "egfMan2" in the blink.Hello reply) with the `egf` protocol: the
client asks for the open script (`egf.GetScript`) and sends its source files as if they were
exported (`egf.SetSource`, binary ESM2 / ESX2 / ESA2 of `blink.esm`); egfMan2 notifies
`egf.ScriptChanged` when another script is open or the received files are saved. See
eq2engine/docs/blink_overview.md.

    class MyLink(blink.Client):
        def create_protocols(self):
            return [self.egf.create_protocol(), ...]
        def on_ready(self):
            if self.server_app == blink.egf.APP:
                self.egf.start()
"""

from .rpc import Protocol

APP = "egfMan2"
PROTOCOL = "egf"


class Script:
	"""The script open in egfMan2, the result of egf.GetScript."""

	def __init__(self, result):
		self.open = bool(result.value("open", False))
		self.file = result.value("file", "")
		self.motion = bool(result.value("motion", False))
		self.base = bool(result.value("base", False))
		self.model = result.value("model", "")
		self.source_dir = result.value("sourceDir", "")
		# the source files the script references, relative to source_dir: (name, received)
		self.sources = [(key.values[0], bool(key.value("received", False)))
			for key in result.find_all("source") if key.values]

	@property
	def name(self):
		return self.file.replace("\\", "/").rsplit("/", 1)[-1]


class EgfLink:
	"""The egf protocol of one client: the open script."""

	def __init__(self, client):
		self.client = client
		self.script = None			# Script, None until GetScript is answered
		self.request = 0			# only the reply of the last GetScript is applied

	def create_protocol(self):
		"""The protocol of a new endpoint (`blink.Client.create_protocols`)."""
		protocol = Protocol(PROTOCOL)
		protocol.add_method("ScriptChanged", self._on_script_changed)
		return protocol

	@property
	def active(self):
		return self.client.server_app == APP and PROTOCOL in self.client.protocols

	def start(self):
		"""blink.Hello is answered by egfMan2."""
		self.reset()
		self.refresh()

	def reset(self):
		self.script = None

	def refresh(self):
		"""Asks egfMan2 for the open script."""
		self.request += 1
		request = self.request

		def received(response):
			if request == self.request:
				self.script = Script(response.result)

		def failed(error):
			self.client.report_error("egf.GetScript", error)

		self.client.protocols[PROTOCOL].remote_call("GetScript").then(received, failed)

	def send(self, files, on_sent=None):
		"""Sends the source files [(name relative to the source directory, bytes)] in their order;
		on_sent(name, path) for each one egfMan2 kept. The script is asked for again after the last
		one (the received marks)."""
		protocol = self.client.protocols[PROTOCOL]
		for index, (name, data) in enumerate(files):
			def received(response, name=name, last=index == len(files) - 1):
				if on_sent:
					on_sent(name, response.result.value("path", ""))
				if last:
					self.refresh()

			def failed(error, name=name):
				self.client.report_error("Send %s" % name, error)

			protocol.remote_call("SetSource", {"file": name}, payload=data).then(received, failed)

	def status_lines(self):
		"""The lines of the UI."""
		if self.script is None:
			return []
		if not self.script.open:
			return ["No script is open in egfMan2"]
		lines = ["Script: %s%s" % (self.script.name, " (base)" if self.script.base else "")]
		for name, received in self.script.sources:
			lines.append("  %s%s" % (name, " (sent, not saved)" if received else ""))
		return lines

	def _on_script_changed(self, ctx, params, payload):
		self.reset()
		self.refresh()
