{ Shared by both installers. Closes this install's own programs, never a copy running from somewhere else (DockIt can be
  installed both by itself and with UtilMax): first politely (--quit), then whatever is left. }
procedure CloseOurs(Names: String);
var
  Locator, Wmi, Procs, Proc: Variant;
  I, Pass, Code: Integer;
  Dir, Path, Name: String;
begin
  Dir := Lowercase(AddBackslash(ExpandConstant('{app}')));
  for Pass := 0 to 1 do
  begin
    try
      Locator := CreateOleObject('WbemScripting.SWbemLocator');
      Wmi := Locator.ConnectServer('.', 'root\CIMV2');
      Procs := Wmi.ExecQuery('SELECT ProcessId, Name, ExecutablePath FROM Win32_Process WHERE ' + Names);
      for I := 0 to Procs.Count - 1 do
      begin
        Proc := Procs.ItemIndex(I);
        if not VarIsNull(Proc.ExecutablePath) then
        begin
          Path := Proc.ExecutablePath;
          Name := Proc.Name;
          if Pos(Dir, Lowercase(Path)) = 1 then
            if Pass = 1 then
              Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /PID ' + IntToStr(Proc.ProcessId), '', SW_HIDE, ewWaitUntilTerminated, Code)
            else if (Lowercase(Name) <> 'utilmaxsettings.exe') and (Lowercase(Name) <> 'dockitsettings.exe') then   { (the windows have no --quit: they are just ended) }
              Exec(Path, '--quit', '', SW_HIDE, ewWaitUntilTerminated, Code);
        end;
      end;
    except
      Log('Could not list running processes: ' + GetExceptionMessage);
    end;
    if Pass = 0 then Sleep(1200);
  end;
end;
