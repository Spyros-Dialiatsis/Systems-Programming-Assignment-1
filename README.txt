Systems Programming - Spring Semester 2022
1st Assignment



A parent process monitors a given directory by creating child processes that scan its files and gather a list of urls present.



Part 1


Compilation

The program is compiled using:
    make
producing executable sniffer in the main directory and worker in bin/. If bin/ does not exist,
    make dir
will make it, along with worker_output/, where the .out output files from the workers are produced. bin/ can be emptied using
    make clean_bin
and worker_output can be emptied using
    make clean_out
. Workers create new files and truncate already existing ones, so, while previous files do not interfere with the program, if <filename>
is placed into the monitored directory while <filename>.out is in worker_output/, its previous contents will be lost. sniffer is executed as:
    ./sniffer [-p path]
as required, from the main directory. Executable worker is used by the program, so bin/ must exist before compiling and bin/worker must exist
while running sniffer.


Directories

The source directory contains all source files (all in C) and the include directory includes all header files. As mentioned above, bin contains
executable worker, which is necessary to run sniffer, and worker_output contains the output files from the worker processes. The program also
produces a directory /tmp/worker_fifos<manager_pid>/ where the named pipes for the communication between manager and workers are stored. 
<manager_pid> is the id of the manager process and this system allows for multiple simultaneous executions of sniffer.


Manager

The manager process is produced from manager.c, worker_queue.c and util.c, with the latter only contributing two utility functions.

The manager initially creates the necessary directories, the listener pipe, and the listener process via execlp. Arguments
    "-m", "-e", "create", "-e", "moved_to"
are passed to inotifywait to enable constant montiring of the directory given and reporting only on the events we are intersted in. In addition
to that, the listener process, before executin inotifywait closes STDERR in order to avoid printing of the initial message, though that is not
necessary for manager's correct execution.

The manager then reads the listener's messages and processes them character by character. Inotifywait's messages are delimeted by '\n' and so,
each time this is detected, the message that has been constructed so far, is considered an event we are interested in and the manager will go
on and assign a file to a worker.

Worker Queue

Manager's management of the workers is done through its Worker Queue. All of the functions that implement Manager-Worker cooperation are in 
worker_queue.c

The Worker Queue is defined as a struct containing a queue for available workers and a list for the busy ones. Each time a file needs to be assigned,
it is passed to the worker at the head - exit - of the queue through the corresponding named pipe, or to a new worker, if no others exist. 

Information on all workers is kept in Worker Nodes, structs containing the worker's id, the file descriptor of their named pipe, and its name.
These Nodes make up the queue and the list. Whenever a worker is assigned a file, its node is put in the busy list. The busy list is necessary
in order to keep information on all workers while they are not available, and thus not in the queue. When a worker is paused, it is put back
at the end of the queue.

Workers are forked and their named pipes are created during the creation of their Worker Nodes, and accordingly, they are signaled to stop during
the deallocation of their Nodes.

During the creation of a new worker, a named pipe must be opened by both the manager and the worker processes. However, calling open in both
processes, will block them until both have succeded. This may lead to a problem, where one of the two will fail, and the other will block forever
(the manager in the worst case). To avoid this, the worker attempts to open the pipe in non-blocking mode. If it succedes, it raises SIGINT as 
part of standard procedure, waiting for a file assignment. Otherwise, it immediately exits. Meanwhile, the manager waits with waitpid for the
worker. If the latter has succeded, manager will know that the worker is stopped, will attempt to open the named pipe as well, and continue.
Otherwise, the manager will detect the worker's failure and act accordingly. In all cases the situation is managed safely. Calling waitpid can
be hindered by signals, with abnormal results. For this reason the file assignment section is deemed critical and all signals are blocked to be
processed afterwards. Workers go on to deactivate non-blocking mode for the pipe with fcntl.

Each worker has a uniquely named pipe, with its name consisting of a common pre-determined prefix, followed by an ascending number.


Workers and Worker-Manager cooperation

All available workers are stopped, by calling raise(SIGINT). When a worker needs to be assigned a file, the manager first writes its full path
in the worker's named pipe and then signals it to continue. For this reason the worker can always expect the complete filename in its named pipe
(except for when it is time to terminate) before scanning it. So, it can use ioctl to see how many bytes it is to read before it reads the file.
When it receives a filename, it goes ahead and scans it.

When the worker is done, it raises SIGINT and the manager receives a SIGCHLD. Manager's handler for this sets a corresponding flag to true, which
notifies it to check for paused workers before assigning the next file and place them at the end of the available queue. If any workers are detected
to have exited or have been killed, the corresponding Worker Node is removed from the Queue (available queue or busy list).


File Scanning

Each worker processes the files assigned to it character by character. This is done to avoid the otherwise dificult handling of cases such as
urls being split between reads. Of course, read is not called for one character at a time. Instead, all characters in the buffer are processed
first and then the buffer is refilled with read().

Url sites are detected using a method reminiscent of string reading by automata. A variable denotes the current state, which is determined by
the current character. These states change as we read the string "http://". When 'h' is read the initial state changes to a second one, which
again changes when the first 't' is read and so on. If something else other than "http://" is read we revert back to the original state, waiting
for the appearance of "http://".

After "http://" is read, we end up in a state where we expect at least one letter in order to continue. From now on, all characters are written
down as we have started reading a url site. However, after the second '/' and any '.', we expect to read a letter or a number, otherwise we 
revert back to the original state and stop writing down the site. When a whitespace character or '/' are detected after we have started to write
a site, the site is considered complete and is saved in a list. If it starts with "www.", this prefix is ignored.


URL List

All url sites are contained in the url list. This list is comprised of URL Nodes containint a string with a site and a number of appearances.
Sites are kept in the list and are written into the output file at the end. The keeping of sites and the writing in the output file is managed
through the functions in url_list.c


Termination

When it is time to terminate, the manager receives SIGINT (or any other signal that denotes termination and can be caught) and starts the termination
process. In order to achieve a smooth conclusion to their work, all processes interpret SIGINT not as a call to immediate termination, but
rather as a call not to accept any other tasks. For this reason, if a manager is in the process of assigning a file, it will continue to do so,
but if it was reading a listener message, without having assigned the file to a worker, it will instead go on to terminate. Likewise, if a worker
is scanning a file, it will continue to do so, and terminate afterwards.

Both the Manager and the Workers have a flag named cont that has value 1 as long as they are to continue. When it is set to 0, they will reach
the end of their loops and continue further into the termination actions.

Because a worker might be paused at the time of termination, the manager will always send a SIGINT first to become blocked and thus pending, followed by
a SIGCONT. If the worker then catches SIGINT it terminates. However, it must be ensured that the manager does not reach raise(SIGSTOP) again.
For this reason, each time the manager signals a worker with these two signals, it calls waitpid for that worker and, according to the results,
either continues if the worker has terminated, or sends the signals again if the worker is paused again.

This is done for all workers through destroy_worker_queue. During the destruction of each Worker Node, the corresponding worker is made sure to
terminate and then its named pipe is deleted.

At the end, the named pipe directory in /tmp/ should be empty, and is deleted by the manager.





Part 2

In the script, we keep two arrays: one for the top level domains and another for their number of appearances. The script only checks worker_output,
as this is the directory designated for .out files. For each file in the directory and for each top level domain, all lines including the top
level domain are found through grep. grep returns the lines and their tokens can be put in an array, with each second element denoting a number
of appearances of a site with the current top level domain. These numbers are added to the total for the domain.

In the end, the results are printed in lines as such:

<tld> <number of appearances>