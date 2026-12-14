import io
import subprocess
import unittest
from unittest.mock import Mock

from neomagic_smoke import wait_for_emulator_exit


class EmulatorExitTest(unittest.TestCase):
    def test_successful_exit(self):
        process = Mock()
        process.wait.return_value = 0
        wait_for_emulator_exit(process, io.StringIO())
        process.wait.assert_called_once_with(timeout=10)

    def test_nonzero_exit_reports_log(self):
        process = Mock()
        process.wait.return_value = 7
        with self.assertRaisesRegex(RuntimeError, "status 7:\nstartup failed"):
            wait_for_emulator_exit(process, io.StringIO("startup failed"))

    def test_exit_timeout_is_failure(self):
        process = Mock()
        process.wait.side_effect = subprocess.TimeoutExpired("86Box", 10)
        with self.assertRaisesRegex(RuntimeError, "did not exit after quit"):
            wait_for_emulator_exit(process, io.StringIO())


if __name__ == "__main__":
    unittest.main()
