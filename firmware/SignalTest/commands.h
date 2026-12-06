// commands.h - executes one JSON command received on the 'cmd' topic.
//   {"id":"k3","op":"record","throttle":30,"tach":2100,"note":"prop on"}
// The function validates the input, performs the change and fills an outcome; cloud_link
// sends the 'ack' and carries out the follow-up actions (republish, reboot ...), so the
// acknowledgement always leaves before a reboot or a PIN change.
#pragma once

struct CmdOutcome {
  char id[28];          // echoed back in the ack
  char op[20];
  bool ok;
  char msg[96];
  // follow-up actions for cloud_link
  bool status_dirty;    // republish 'status' (settings changed)
  bool log_dirty;       // republish the whole 'log'
  bool new_pin;
  bool wifi_reset;
  bool reboot;
};

void cmd_execute(const char* json, CmdOutcome& out);
